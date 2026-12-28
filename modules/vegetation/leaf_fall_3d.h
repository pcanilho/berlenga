/**************************************************************************/
/*  leaf_fall_3d.h                                                        */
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

#include "core/math/random_pcg.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/templates/safe_refcount.h"
#include "scene/3d/node_3d.h"
#include "scene/resources/mesh.h"
#include "scene/resources/multimesh.h"

class MultiMeshInstance3D;

// Falling and blown leaves (docs/ideas/wind.md, "Leaves"): leaves detach from the crowns near the camera as
// the season sheds them and the wind tears them off, fall as flat plates through the shared wind
// (WeatherMap3D) with the quasi-steady fluttering and tumbling model of Andersen, Pesavento and Wang (2005),
// settle on the ground and lift again when the near-ground wind passes the threshold for loose litter.
// Drawn as one MultiMesh per leaf mesh, so the path tracer sees real leaves.
class LeafFall3D : public Node3D {
	GDCLASS(LeafFall3D, Node3D);

public:
	struct Crown {
		Vector3 center; // world, the crown's middle
		Vector3 radii = Vector3(3, 3, 3); // ellipsoid half sizes
		int kind = 0; // index into leaf kinds
		float leaves = 20000.0f; // leaves on the crown
		float shed_daily = -1.0f; // share of its leaves the season sheds a day; < 0 uses shed_rate
		bool automatic = false; // made from a VegetationField3D's crowns
	};
	struct Kind {
		Ref<Mesh> mesh;
		float length = 0.08f; // m, chord
		float area = 0.003f; // m2
		float mass = 0.0003f; // kg
		float flutter = 1.0f; // 0: falls straight (needles), 1: a broad leaf's full lift and tumbling
		int group_first = -1; // kinds made together (a species' variants): a crown picks among them
		int group_count = 1;
		// Its small leaves (LeafFall3D::_small_mesh()), as the mesh made for them lies: its chord along x, its span along z.
		Basis turn; // from there to the mesh
		Vector3 extents;
		LocalVector<Vector3> facing; // where its surface looks, at points spread evenly over it
		LocalVector<Vector3> lit; // and the normals it is lit with there
		LocalVector<float> bend; // and how fast those turn there, squared, in radians a metre
		LocalVector<uint32_t> hidden; // of those points (a bit each), by where the viewer is (_seen_from()): behind the rest of the leaf
		float curl = 1.0f; // the area it shows over that of its outline laid flat
		LocalVector<float> shares; // of the small ones drawn, by how small they look (LeafFall3D::_drawn_shares())
	};

private:
	struct Leaf {
		Vector3 p;
		Vector3 v;
		Basis b; // columns: chord, normal (y), span
		Vector3 w; // angular velocity, world
		float age = 0.0f;
		float lying = -1.0f; // seconds on the ground; < 0 aloft
		float scale = 1.0f;
		uint16_t kind = 0;
		uint8_t on = 0; // what it lies on: SURFACE_*
		bool buried = false; // snow fell over it
		bool alive = false;
		int place = -1; // its instance in its kind's MultiMesh, kept while it lives; -1 until it is first drawn
		bool placed = false; // its place held it last upload
		bool small = false; // drawn as one a few pixels small
		int left_place = -1; // the one it is still drawn at, among the others, as that changes
	};
	enum {
		SURFACE_GROUND,
		SURFACE_SNOW,
		SURFACE_WATER,
		SURFACE_ICE,
	};
	// The top the leaf meets: ground, the snow on it, open water over it, or lake ice (WorldSnow, WorldWater).
	float _surface_at(const Vector3 &p_p, uint8_t &r_on) const;

	bool enabled = true;
	int max_leaves = 3000;
	Vector3 spawn_cam; // The camera this step, for _spawn's choice of a leaf to give up when full.
	// The leaves in the order _spawn gives them up, as heaps made at a step's first spawn over the budget: a strong wind
	// sheds hundreds of leaves a step, each of which went over every leaf.
	struct GiveUp {
		float key = 0.0f; // seconds lain, or squared distance to the camera
		int index = 0;
	};
	struct GiveUpLater {
		_FORCE_INLINE_ bool operator()(const GiveUp &p_a, const GiveUp &p_b) const {
			return p_a.key != p_b.key ? p_a.key < p_b.key : p_a.index > p_b.index; // the most first, then the lowest index
		}
	};
	LocalVector<GiveUp> longest_lying;
	LocalVector<GiveUp> farthest;
	bool longest_made = false;
	bool farthest_made = false;
	void _forget_give_up(); // the leaves moved, settled or lifted: the heaps are out of date
	static void _give_up_push(LocalVector<GiveUp> &r_heap, float p_key, int p_index);
	int _leaf_to_give_up(const Vector3 &p_p); // for a new leaf at p_p; -1: none
	float range = 60.0f; // m from the camera that leaves are kept and crowns shed
	float shed_rate = 0.002f; // share of a crown's leaves a day that the season alone sheds (autumn peak)
	float wind_shed = 1.0f; // extra shedding at 10 m/s, as a multiple of the season's (grows with the wind squared)
	float lift_speed = 4.0f; // m/s at 10 cm over the ground that lifts loose dry leaves (litter threshold)
	float creep_speed = 2.0f; // m/s at 10 cm over the ground that slides and flips lying leaves along it (half on ice)
	float field_litter = 40.0f; // loose leaves per m2 under full litter (VegetationField3D.get_litter_at) the wind can take; 0: off
	float field_accum = 0.0f;
	float field_timer = 0.0f;
	LocalVector<ObjectID> litter_fields; // the fields whose litter and leaf drifts the ground leaves read
	int crept_count = 0;
	LocalVector<class VegetationField3D *> _find_fields() const;
	// The litter (0..1, -1 without a field) and leaf drift (1 neutral) at a point, from the fields.
	float _field_litter_at(const Vector3 &p_p, float &r_drift);
	HashMap<Vector2i, Vector2> field_cache; // 0.5 m cells: litter, drift (the drift samples the terrain round it)
	float litter_density = 0.0f; // loose leaves per m2 on the ground near the camera that the wind can take
	float lie_time = 180.0f; // s a leaf lies before it is recycled (it joins the litter)
	float air_density = 1.2f;
	NodePath weather_map;
	bool auto_crowns = true; // take the crowns near the camera from the scene's VegetationField3D nodes
	NodePath vegetation_field; // one field only; empty: every VegetationField3D in the scene
	float leaf_area_index = 4.0f; // one-sided leaf area per crown ground area, for the leaves a crown holds
	float auto_timer = 0.0f;
	int auto_day = -1;
	Dictionary auto_season, auto_season_next;
	HashMap<int, int> preset_kind; // tree preset -> first kind, made on the day in preset_kind_day
	HashMap<int, int> preset_kind_day;
	HashMap<int, float> preset_shed; // share a day, today

	LocalVector<Kind> kinds;
	LocalVector<Crown> crowns;
	LocalVector<Leaf> leaves;
	LocalVector<uint32_t> free_slots;
	LocalVector<float> shed_accum; // per crown
	float litter_accum = 0.0f;
	RandomPCG rng;
	LocalVector<MultiMeshInstance3D *> draws; // per kind
	LocalVector<Ref<MultiMesh>> multimeshes;
	int alive_count = 0;
	int lifted_count = 0;
	int kicked_count = 0;
	float leeway = 0.03f; // share of the 10 m wind a floating leaf drifts at, over the water's current
	HashMap<ObjectID, Vector3> body_last; // world_contact bodies' positions last step
	HashMap<ObjectID, float> body_kick_accum;
	LocalVector<Vector4> kick_sp; // a body's sphere set (WorldContracts::contact_spheres), reused
	LocalVector<Vector3> kick_vel;
	void _kick_step(float p_delta, const Vector3 &p_cam);
	float step_ms = 0.0f;
	uint64_t moves = 0; // over the run (get_step_counts())
	uint64_t physics_steps = 0;
	uint64_t step_usec = 0;
	uint64_t aloft_moved = 0;
	mutable SafeNumeric<uint64_t> flown_together;
	mutable SafeNumeric<uint64_t> flown_groups;
	mutable uint64_t flown_alone = 0;

	Vector3 _camera_position() const;
	float _ground_at(const Vector3 &p_p) const;
	int _spawn(const Vector3 &p_p, const Vector3 &p_v, int p_kind, bool p_lying); // the slot, -1 none
	void _step(float p_delta);
	// A leaf's step worked out ahead on the worker threads (_step_ahead).
	struct StepAhead {
		Vector3 at; // where air was sampled
		Vector3 over; // where ground was read
		float ground = 0.0f; // _surface_at() there, once surface is set
		uint8_t on = 0;
		bool surface = false;
		Vector3 air;
		Vector3 p, v;
		Basis b;
		Vector3 w;
		bool valid = false;
	};
	struct StepAheadPass {
		const class WorldWeather *weather = nullptr;
		float delta = 0.0f;
		bool fire = false; // the fires' indraft needs the surface under the leaf: its flight waits for _step_leaf()
	};
	static constexpr uint32_t STEP_AHEAD_CHUNK = 128;
	LocalVector<StepAhead> step_ahead;
	void _step_ahead(uint32_t p_chunk, StepAheadPass *p_pass);
	LocalVector<Vector3> water_at; // _surfaces_ahead(): where the water is asked for, and its answers
	LocalVector<float> water_height;
	void _surfaces_ahead();
	void _fly(const Kind &p_kind, float p_scale, const Vector3 &p_air, float p_delta, Vector3 &r_p, Vector3 &r_v, Basis &r_b, Vector3 &r_w) const;
	void _step_leaf(Leaf &p_leaf, float p_delta, const class WorldWeather *p_weather, const StepAhead *p_ahead);
	LocalVector<Vector<float>> upload_buffers; // per kind
	// The leaf drawn at each place of each kind (an index into leaves), -1 where one died: the leaves after it keep
	// their places, so each is drawn with its own transform of the frame before.
	LocalVector<LocalVector<int>> places;
	float min_pixels = 1.0f; // a leaf is drawn at least this wide, and fewer of them for the same cover; 0: off
	float _pixel_angle() const;
	static Ref<Mesh> _small_mesh(Kind &r_kind);
	static void _drawn_shares(Kind &r_kind);
	float _smoothed_bend() const;
	uint32_t _draw_of(const Leaf &p_leaf, bool p_small) const { return p_leaf.kind + (p_small ? kinds.size() : 0); }
	bool _small_basis(uint32_t p_index, const Transform3D &p_camera, float p_least, float p_smoothed, Basis &r_basis) const;
	bool upload_pending = false;
	float step_due = 0.0f; // s, the physics steps the leaves have not been moved over yet
	void _rebuild_draws();
	struct UploadPass {
		const LocalVector<int> *at = nullptr; // the draw's places
		uint32_t draw = 0; // the kind, or that and kinds.size() for its small ones
		Transform3D camera;
		float least = 0.0f;
		float smoothed = 0.0f; // LeafFall3D::_smoothed_bend()
		float *buffer = nullptr;
	};
	static constexpr uint32_t UPLOAD_CHUNK = 512;
	void _upload_places(uint32_t p_chunk, UploadPass *p_pass);
	void _upload();
	void _refresh_auto_crowns(const class WorldWeather *p_weather, const Vector3 &p_camera);

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	void set_enabled(bool p_v) { enabled = p_v; }
	bool is_enabled() const { return enabled; }
	void set_max_leaves(int p_v);
	int get_max_leaves() const { return max_leaves; }
	void set_range(float p_v) { range = MAX(p_v, 1.0f); }
	float get_range() const { return range; }
	void set_shed_rate(float p_v) { shed_rate = MAX(p_v, 0.0f); }
	float get_shed_rate() const { return shed_rate; }
	void set_wind_shed(float p_v) { wind_shed = MAX(p_v, 0.0f); }
	float get_wind_shed() const { return wind_shed; }
	void set_lift_speed(float p_v) { lift_speed = MAX(p_v, 0.1f); }
	float get_lift_speed() const { return lift_speed; }
	void set_litter_density(float p_v) { litter_density = MAX(p_v, 0.0f); }
	float get_litter_density() const { return litter_density; }
	void set_lie_time(float p_v) { lie_time = MAX(p_v, 0.0f); }
	float get_lie_time() const { return lie_time; }
	void set_weather_map(const NodePath &p_v) { weather_map = p_v; }
	NodePath get_weather_map() const { return weather_map; }
	void set_auto_crowns(bool p_v);
	bool is_auto_crowns() const { return auto_crowns; }
	void set_vegetation_field(const NodePath &p_v) {
		vegetation_field = p_v;
		auto_timer = 0.0f;
	}
	NodePath get_vegetation_field() const { return vegetation_field; }
	void set_leaf_area_index(float p_v) { leaf_area_index = MAX(p_v, 0.0f); }
	float get_leaf_area_index() const { return leaf_area_index; }
	// The share of a tree preset's leaves the season sheds a day, as the automatic crowns use it.
	float get_preset_shed_daily(int p_preset) const;
	// Take the automatic crowns round a point now (they refresh every 2 s round the camera on their own).
	void refresh_crowns_near(const Vector3 &p_position);

	// A leaf kind: its mesh at true size (chord along x, blade normal along y) and its flat-plate numbers.
	int add_kind(const Ref<Mesh> &p_mesh, float p_length, float p_area, float p_mass, float p_flutter);
	// A tree species' falling leaves from TreeGenerator (make_leaf_mesh, get_leaf_physics): p_variants kinds
	// (curled, dead brown), dry leaves' mass by default. Returns the first kind; crowns given it pick among all.
	int add_tree_kinds(int p_preset, const Dictionary &p_season, int p_variants = 4, bool p_dry = true);
	int add_plant_kinds(int p_preset, const Dictionary &p_season, int p_variants = 4);
	void clear_kinds();
	int get_kind_count() const { return kinds.size(); }
	// A crown that sheds: its middle, its half sizes, its leaf kind and how many leaves it holds.
	int add_crown(const Vector3 &p_center, const Vector3 &p_radii, int p_kind, float p_leaves);
	void clear_crowns();
	int get_crown_count() const { return crowns.size(); }
	// Drop a leaf now (tests, scripted gusts).
	void drop_leaf(const Vector3 &p_position, int p_kind);

	int get_leaf_count() const { return alive_count; }
	int get_lifted_count() const { return lifted_count; }
	int get_kicked_count() const { return kicked_count; }
	int get_crept_count() const { return crept_count; } // leaves that have slid along the ground
	int get_sliding_count() const;
	void set_creep_speed(float p_v) { creep_speed = MAX(p_v, 0.1f); }
	float get_creep_speed() const { return creep_speed; }
	void set_field_litter(float p_v) { field_litter = MAX(p_v, 0.0f); }
	float get_field_litter() const { return field_litter; }
	int get_floating_count() const;
	int get_buried_count() const;
	void set_leeway(float p_v) { leeway = MAX(p_v, 0.0f); }
	float get_leeway() const { return leeway; }
	void set_min_pixels(float p_v) { min_pixels = MAX(p_v, 0.0f); }
	float get_min_pixels() const { return min_pixels; }
	float get_step_time() const { return step_ms; }
	// Totals over the run, for the benches: what the leaves' steps really did.
	Dictionary get_step_counts() const;
	// Per leaf, for checks: position, velocity, normal; lying flag in w of the position.
	PackedVector4Array get_leaf_states() const;
	PackedVector3Array get_leaf_velocities() const;
	PackedVector3Array get_leaf_normals() const;

	// The quasi-steady plate model alone (one leaf, still air or a given wind), for the bench: steps p_seconds
	// and returns the path as (x, y, z, angle of the normal from up in degrees).
	static PackedVector4Array simulate_plate(float p_length, float p_area, float p_mass, float p_flutter, const Vector3 &p_wind, float p_tilt_degrees, float p_seconds, float p_air_density = 1.2f);
};
