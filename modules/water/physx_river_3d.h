/**************************************************************************/
/*  physx_river_3d.h                                                      */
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

#include "water_body_contacts.h"
#include "water_raster_reflections.h"
#include "water_solver.h"

#include "core/os/mutex.h"
#include "core/templates/a_hash_map.h"
#include "core/templates/hash_map.h"
#include "core/templates/safe_refcount.h"
#include "scene/3d/path_3d.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/material.h"

#include "modules/world/world_contracts.h"

#include <atomic>
#include <memory>

class MeshInstance3D;
class Texture2DRD;

// A river drawn as a path. Each curve point carries a width and optionally a
// depth; the river carries one discharge (m^3/s). The surface never runs
// uphill (a running minimum downstream, as Horizon's and Peytavie et al.'s
// river tools do); where it drops faster than max_slope it steps as a
// cascade. Depth where none is given is Manning's normal depth for the
// discharge, width, slope and roughness; speed follows by continuity, and
// across the channel each strip carries flow as depth^(5/3) (the divided
// channel method), so the middle runs fastest and the banks are still. White
// water rises with the Froude number and at the foot of every cascade and is
// carried downstream. The surface is a mesh of its own (the path tracer sees
// it as a water medium), and sample_height() / sample_flow() give buoyancy
// the same river.
// The river surface's shader (per vertex: UV2 flow, COLOR.r (depth + 1) / 4, COLOR.g white water, COLOR.b bank
// fade); PhysXLiveWater3D draws with it too.
const String &physx_river_water_shader_src();

class PhysXRiver3D : public Path3D, public WorldWaterProvider {
	GDCLASS(PhysXRiver3D, Path3D);

	WaterBodyContacts body_contacts; // world_contact bodies push the ripples (docs/ideas/world-links.md)

public:
	struct Section {
		Vector3 centre; // local, at the surface
		Vector3 side; // local, horizontal unit vector to the left bank
		float s = 0.0f; // arc length, m
		float width = 0.0f;
		float surface = 0.0f; // local y
		float slope = 0.0f; // surface slope used for Manning (smoothed)
		float speed = 0.0f; // mean speed, m/s
		float foam = 0.0f; // 0..1 white water on the centre line
		bool cascade = false;
		float curvature = 0.0f; // 1/m, positive turning towards +side
		float carve_bed = 0.0f; // local y of the carved channel's floor
		float carve_top = 0.0f; // local y of the uncarved ground at the centre
		// Across: half_extent / cross_segments spacing, from -half to +half.
		LocalVector<float> depth; // water depth per cross sample (<= 0 dry)
		LocalVector<float> speed_at; // along-stream speed per cross sample
		LocalVector<float> across_at; // speed towards the left bank per cross sample
		LocalVector<float> foam_at; // white water per cross sample
		LocalVector<float> psi_at; // stream function (m^3/s from the right bank) per cross sample
		float discharge = 0.0f; // m^3/s here: the river's own plus tributaries joined upstream
		float psi_right = 0.0f; // psi on the right bank (lowered by tributaries joining from the right)
		float mouth_fade = 1.0f; // 1 on the river, fading to 0 past its mouth into the water it joins
		bool fall_drop = false; // the ribbon from here to the next section is under a waterfall's jet (hidden)
		float plunge = 0.0f; // 0..1 white water where a waterfall's jet lands
		float froude = 0.0f; // section Froude number Q / (A sqrt(g A / T))
		float critical = 0.0f; // local y of the critical-depth surface (-INF: none)
		float jump = 0.0f; // > 0 at a hydraulic jump's toe: the upstream Froude number Fr1
		float jump_foam = 0.0f; // 0..1 white water in a jump's roller
		float tilt = 0.0f; // surface rise per m towards the left bank (bend superelevation)
		LocalVector<float> wave_at; // standing cross-wave height per cross sample (supercritical flow), m
		// An undular jump's (or a roller's tail) stationary wave train passing here: amplitude (m), wavenumber
		// (rad/m), the toe's arc length and the decay length (m); the shader draws it (finer than the sections).
		float wave_amp = 0.0f;
		float wave_k = 0.0f;
		float wave_s0 = 0.0f;
		float wave_decay = 1.0f;
	};
	// A free overfall: the water leaves the lip and falls clear of the ground.
	struct Fall {
		int brink = 0; // last section above the lip
		int foot = 0; // first section at the bottom
		float lip_s = 0.0f; // arc length of the lip
		Vector3 lip; // local, centre of the lip on the bed
		Vector3 tangent; // local, horizontal downstream
		Vector3 side; // local, horizontal to the left bank
		float pool = 0.0f; // local y of the water the jet lands in
		float height = 0.0f; // lip surface to pool, m
		float q = 0.0f; // mean unit discharge at the lip, m^2/s
		float lip_speed = 0.0f; // m/s
		float impact_speed = 0.0f; // m/s
		float land_s = 0.0f; // arc length where the centre of the jet lands
		float breakup = 0.0f; // m of fall over which the sheet breaks up (Horeni)
		float width = 0.0f; // wet width at the lip
	};

private:
	PackedFloat32Array widths;
	PackedFloat32Array depths;
	float default_width = 4.0f;
	float discharge = 2.0f; // m^3/s
	// Storm flow (docs/ideas/rain.md, step 3): the world's runoff (WeatherRunoff3D) reaching the river's upstream end
	// is added to its discharge, so it rises and runs faster in rain and falls back after.
	bool rain_response = true;
	float rain_discharge = 0.0f; // m^3/s from the runoff at the last build
	double rain_check = 0.0; // s until the runoff is read again
	void _rain_response_update(double p_delta);
	// High-water marks (WorldWater.high_water_at, docs/ideas/water.md "High-water marks"): each section keeps the
	// stage of its median annual flood (flood_peak_ratio times its base flow, on flood_peak_day) and the highest storm
	// stage it reached in the last year, both as local surface heights; flood_clock counts the weather's days.
	float flood_peak_ratio = 6.0f;
	int flood_peak_day = 110;
	std::atomic<double> flood_clock{ 0.0 }; // advanced on the physics tick, read by high_water_at on any thread
	LocalVector<float> flood_season;
	LocalVector<float> flood_storm;
	LocalVector<double> flood_storm_t;
	void _flood_marks_update();
	// Suspended load (WorldWater sediment, kg/m3: x mineral, y ash) per cross-section and lane across it (section-major),
	// carried down each lane at its speed and spread across by turbulence; the sources the contract hands in (kg/s), held
	// until the caller's next call; what settled out (kg/m2); the shading reads it from a texture, sections by lanes.
	LocalVector<Vector2> sed_c;
	LocalVector<Vector2> sed_bed;
	int sed_lanes = 0;
	LocalVector<Vector2> sed_src;
	LocalVector<uint64_t> sed_src_frame;
	LocalVector<float> sed_src_age; // s since the source was last given
	float sed_s0 = 0.0f;
	float sed_ds = 0.0f;
	bool sed_any = false;
	double sed_tex_wait = 0.0;
	Ref<ImageTexture> sediment_tex;
	void _sediment_resample();
	void _sediment_update(double p_delta);
	void _sediment_texture();
	bool _sediment_cell(const Vector3 &p_position, int &r_k, int &r_j) const;
	Vector2 _sediment_lookup(const LocalVector<Vector2> &p_field, const Vector3 &p_world_pos) const;
	float roughness = 0.035f; // Manning n
	float max_slope = 0.08f; // steeper drops are cascades
	bool gradually_varied_flow = true; // standard step profile (backwater, drawdown, jumps) instead of normal depth
	bool bend_superelevation = true; // the surface banks up against the outside of bends
	bool standing_waves = true; // undular jump trains and supercritical cross-waves
	bool snap_to_ground = true;
	float ground_probe_height = 50.0f; // how far above the curve the ground rays start
	float ground_probe_depth = 200.0f; // how far below the curve they look
	int ground_probe_tries = 0; // builds put off while no ray found the ground (a floor joining the space late)
	uint32_t ground_collision_mask = 1;
	uint32_t obstacle_collision_mask = 0; // rocks measured on top of the (base) ground
	float step_length = 1.0f; // m between cross-sections
	int cross_segments = 12;
	float bank_margin = 1.0f; // m of ribbon past each bank, for the waterline fade
	float foam_persistence = 4.0f; // s
	// What the water carries at every flow (docs/ideas/water.md "River water is not pure water"): its dissolved
	// organic matter's absorption at 440 nm (per metre; median of 110 Waikato river sites 2018-2023, 0.96) and its
	// clarity (black disc sighting range, m; about the middle of 96 New Zealand rivers at baseflow, Davies-Colley and
	// Close 1990), from which the fine wash load is found. 0 clarity: no wash load.
	float dissolved_organic_absorption = 0.96f;
	float clarity = 3.0f;
	void _optics_material();
	Ref<ShaderMaterial> water_material;
	int water_type = 0; // WaterTypes::Type
	bool carve = false;
	float carve_depth = 1.0f; // m below the uncarved ground at the centre
	float carve_bank_slope = 0.5f; // m of rise per m outside the banks
	float carve_falloff = 2.0f; // m past the banks over which the brush fades
	float carve_cell_size = 0.5f;
	NodePath base_height_source;

	// The live window: shallow-water simulation on a square round the camera.
	bool live_flow = false;
	bool raster_reflections = true;
	WaterRasterReflections raster_reflection_state;
	float live_domain_size = 48.0f; // m
	int live_grid_resolution = 192;
	float wall_friction = 1.5f; // 1/s, along rocks and banks
	float flow_foam = 0.25f; // a river runs fast everywhere: less than the sea's 1
	float flow_foam_persistence = 4.0f; // s
	bool flow_foam_impact = true; // also where the water runs into things (water_ripple.glsl)
	bool live_advected_ripples = true; // ripples carried along the live flow's real paths (water_flow_offset.glsl)
	bool live_surface_waves = true; // dispersive surface waves over the live window (water_surface_waves.glsl)
	float live_surface_wave_strength = 1.0f;
	float live_near_mesh_spacing = 0.1f; // m between vertices of the ribbon inside the live window (0: off)
	float live_near_mesh_used = 0.0f; // the spacing the last build used (raised to stay inside the budget)
	float live_damping = 0.05f;
	NodePath live_follow; // empty: the viewport's camera

	WaterSolver live_solver;
	bool live_configured = false;
	bool live_bound = false;
	bool live_fields_dirty = false;
	Vector2 live_center;
	Ref<Texture2DRD> live_height_tex;
	Ref<Texture2DRD> live_flow_tex;
	Ref<Texture2DRD> live_offset_tex;
	Ref<Texture2DRD> live_wave_tex;
	RID live_wave_rid;
	Vector<float> live_height_cache;
	Vector<float> live_velocity_cache;
	PackedFloat32Array live_depth; // still-water depth per window cell, for the tilt fit
	Vector3 live_tilt; // the window's mean plane (h0, dh/dx, dh/dz), taken out
	float live_lift = 0.0f; // the most the live water may raise the ribbon (m), as the cull box has it
	AABB ribbon_box; // the ribbon with its standing waves
	int live_refresh = 0;
	bool contact_wetness = true;
	uint64_t contact_wet_serial = 0;
	int contact_wet_skip = 0; // reads to drop after the window moves (taken before it moved)
	Vector<float> contact_wet_cells;
	void _live_wet_ground();

	// Joins: where the river ends (a lake, the sea, or another river), and the
	// rivers flowing into this one.
	NodePath mouth_target;
	// Lake outlets (docs/ideas/water.md "Lake outlets"): a river leaving a lake takes its discharge from the
	// lake's head over its sill (a broad-crested weir).
	NodePath source_lake;
	float outlet_coefficient = 0.85f; // the weir's discharge coefficient (0.85 rough natural sill, 1 smooth crest)
	float outlet_discharge = -1.0f; // m^3/s from the lake at the last build (< 0 without a lake)
	float outlet_head = 0.0f; // m, the lake above the sill at the last build
	ObjectID source_id; // the lake this river last registered its outlet with
	float outlet_free = 0.0f; // m^3/s the sill would pass with free flow over it (critical depth on the crest)
	float outlet_crest = 0.0f; // world height of the sill
	float outlet_crest_s = 0.0f; // its arc length
	float outlet_level = 0.0f; // the lake's world level
	Vector3 outlet_at; // world, the sill's centre
	Vector3 outlet_dir; // world, downstream
	float outlet_width = 1.0f;
	void _register_outlet();
	float mouth_blend = 6.0f; // m past the shoreline over which the ribbon fades into the water it joins
	struct Tributary {
		ObjectID river;
		Vector3 at; // world, its mouth
		float s = 0.0f; // where it joins this river (found on each build)
		float discharge = 0.0f;
		bool from_right = false;
	};
	LocalVector<Tributary> tributaries;
	ObjectID mouth_id; // what this river last registered with
	float mouth_level_seen = -Math::INF; // the target river's surface at the join, last build

	// Waterfalls (see docs/ideas/water.md "Step 4f").
	float fall_min_height = 1.5f; // m; 0 turns falls off (every drop stays a cascade)
	float bed_conductivity = 0.01f; // m/s, the bed's hydraulic conductivity (coarse gravel); 0: ponds fill to the brim
	PackedVector3Array fall_exclusions; // lip and foot pairs of faces drawn by another node (PhysXWaterfalls3D)
	bool fall_spray = true;
	bool fall_mist = true;
	bool fall_sound = true;
	float fall_sound_volume_db = 0.0f; // added to the level from the fall's acoustic power
	float fall_mist_amount = 1.0f; // scales the mist each fall makes (its own grid, without a PhysXFlow3D)
	Ref<ShaderMaterial> fall_material;
	LocalVector<Fall> falls;
	LocalVector<Node3D *> fall_effects; // spray particles and mist emitters, rebuilt with the falls

	MeshInstance3D *mesh_instance = nullptr;
	MeshInstance3D *fall_instance = nullptr;
	LocalVector<Section> sections;
	bool build_pending = false;
	double water_time = 0.0;

	float _point_value(const PackedFloat32Array &p_values, int p_index, float p_default) const;
	void _queue_build();
	void _on_ground_edited(const Rect2 &p_area);
	uint64_t ground_edit_builds = 0;
	void _build();
	void _build_inner();
	void _build_mesh();
	void _find_falls(PhysicsDirectSpaceState3D *p_space, const LocalVector<float> &p_bed, float p_ds);
	void _build_fall_mesh();
	void _build_fall_effects();
	void _on_curve_changed();
	void _solve_flow(float p_ds);
	void _solve_standing_waves();
	bool _strip_at(const Vector3 &p_world, int &r_section, float &r_t, float &r_n) const;
	float _psi_at(const Vector3 &p_world, float &r_depth) const;
	void _live_fields(PackedFloat32Array &r_depth, PackedFloat32Array &r_flux) const;
	void _live_update(double p_delta);
	void _live_stop();
	void _live_material();
	void _live_fit_tilt();
	void _live_fit_lift();
	void _update_cull_box();
	Node *_mouth_node() const;
	void _register_mouth();
	void _unregister_mouth();
	Node *_source_node() const;
	void _measure_outlet(PhysicsDirectSpaceState3D *p_space, const Ref<Curve3D> &p_curve, float p_ds);
	void _unregister_outlet();
	void _on_target_rebuilt();
	bool _ground_at(PhysicsDirectSpaceState3D *p_space, const Vector3 &p_local, float &r_y, uint32_t p_mask) const;
	bool _base_ground_at(PhysicsDirectSpaceState3D *p_space, const Vector3 &p_local, float &r_y) const;
	float _carve_target(const Section &p_sec, float p_n, float &r_mask) const;
	bool _locate(const Vector3 &p_world, int &r_section, float &r_t, float &r_n) const;
	// What _locate() reads of the node, taken once: a batch of reads (contract_water_heights_at) takes it once for
	// all its points, instead of a Ref copy of the curve and the global transform per point (on workers, the curve's
	// reference count was one shared counter every thread wrote to, issue 431).
	// What the water reads (height, depth, flow, foam, high water) see: the last finished build and the live window's
	// last read-back, each published whole. WorldWater is read from workers the main thread does not wait on
	// (vegetation streaming); a rebuild clears and refills `sections` on the physics tick, and a read in between indexed
	// an empty list. Readers hold the snapshot they took; the main thread swaps in the next under read_mutex.
	// Where a stretch of the river can answer for a place at all (_reach_of()): its centre line's plan box, grown by
	// base metres and by rise more for every metre the place lies above or below it.
	struct Reach {
		float x0 = INFINITY, x1 = -INFINITY, z0 = INFINITY, z1 = -INFINITY; // local plan
		float y0 = INFINITY, y1 = -INFINITY;
		float base = 0.0f;
		float rise = 0.0f;
		float along = INFINITY; // m from the section's line, at the river's height, past which a place is not in it (sharp turns)

		// To the farther end of the stretch, up or down.
		float off_level(float p_y) const { return MAX(MAX(y1 - p_y, p_y - y0), 0.0f); }
		bool holds(float p_x, float p_y, float p_z) const {
			const float g = base + rise * off_level(p_y);
			return !(p_x < x0 - g || p_x > x1 + g || p_z < z0 - g || p_z > z1 + g); // an endless g holds everything
		}
		// holds() somewhere in the box (local): the farthest height in it reaches the farthest.
		bool holds_in(const AABB &p_box) const {
			const Vector3 to = p_box.get_end();
			const float g = base + rise * MAX(off_level(p_box.position.y), off_level(to.y));
			return !(to.x < x0 - g || p_box.position.x > x1 + g || to.z < z0 - g || p_box.position.z > z1 + g);
		}
		// No point of the stretch's curve lies nearer than this (squared).
		float distance_squared(float p_x, float p_y, float p_z) const {
			const float dx = MAX(MAX(x0 - p_x, p_x - x1), 0.0f), dy = MAX(MAX(y0 - p_y, p_y - y1), 0.0f), dz = MAX(MAX(z0 - p_z, p_z - z1), 0.0f);
			return dx * dx + dy * dy + dz * dz;
		}
	};
	struct ReadBuild {
		LocalVector<Section> sections;
		Ref<Curve3D> curve; // a baked copy: the node's curve may change before the rebuild that follows it
		Transform3D xf;
		Transform3D inv;
		float bank_margin = 0.0f;
		int cross_segments = 0;
		uint64_t generation = 0; // unique per snapshot (_locate()'s memo)
		Reach reach; // the whole river
		LocalVector<Reach> reaches; // REACH_SECTIONS sections each
		Reach flood_reach; // the same for the floodplain (get_high_water_at())
		LocalVector<Reach> flood_reaches;
		float flood_width = 0.0f; // the floodplain's width over the river's
		Vector3 ends[2]; // of the curve
		LocalVector<float> flood_season;
		LocalVector<float> flood_storm;
		LocalVector<double> flood_storm_t;
	};
	struct ReadLive {
		int n = 0;
		float size = 0.0f;
		Vector2 center;
		Vector3 tilt;
		Vector<float> height; // shared with live_height_cache until the next read-back writes it
		Vector<float> velocity;
	};
	mutable Mutex read_mutex;
	std::shared_ptr<const ReadBuild> read_build;
	std::shared_ptr<const ReadLive> read_live;
	uint64_t read_serial = 0;
	static constexpr int REACH_SECTIONS = 16;
	// Of a strip p_width times the river's own, plus its bank margin.
	static void _reach_of(const ReadBuild &p_build, float p_width, Reach &r_whole, LocalVector<Reach> &r_reaches);
	static bool _may_hold(const ReadBuild &p_build, const Reach &p_whole, const LocalVector<Reach> &p_reaches, const Vector3 &p_local);
	void _publish_build();
	void _publish_live();
	std::shared_ptr<const ReadBuild> _read_build() const;
	std::shared_ptr<const ReadLive> _read_live() const;

	struct LocateFrame {
		std::shared_ptr<const ReadBuild> build;
		std::shared_ptr<const ReadLive> live;
		const Curve3D *curve = nullptr;
		Transform3D xf;
		Transform3D inv;
	};
	bool _locate_frame(LocateFrame &r_frame) const;
	bool _locate_in(const LocateFrame &p_frame, const Vector3 &p_world, int &r_section, float &r_t, float &r_n) const;
	bool _locate_near(const ReadBuild &p_build, const Vector3 &p_world, const Vector3 &p_local, int &r_section, float &r_t, float &r_n) const;
	float _sample_height_in(const LocateFrame &p_frame, const Vector3 &p_world_pos) const;
	bool _locate_compute(const ReadBuild &p_build, const Vector3 &p_local, int &r_section, float &r_t, float &r_n) const;
	bool _strip_in(const LocateFrame &p_frame, const Vector3 &p_world, int &r_section, float &r_t, float &r_n) const;
	static float _live_height_in(const ReadLive *p_live, const Vector3 &p_world);
	static Vector2 _live_velocity_in(const ReadLive *p_live, const Vector3 &p_world);

	// _locate()'s answers by exact query point (memoisation): a scan that asks the same points again and again (the
	// weather's 12 h spin-up reads every river at each spray cell some 45 times, issue 431) finds the closest point on
	// the curve once per point. Each answer is what the full search returns for those bits on one ReadBuild snapshot
	// (its sections, curve, bank_margin and transform); a newer snapshot drops it. Sharded by point so worker threads
	// seldom wait on one another.
	struct LocateKey {
		uint32_t x = 0, y = 0, z = 0;
		bool operator==(const LocateKey &p_o) const { return x == p_o.x && y == p_o.y && z == p_o.z; }
	};
	struct LocateKeyHasher {
		static uint32_t hash(const LocateKey &p_k) { return hash_fmix32(hash_murmur3_one_32(p_k.z, hash_murmur3_one_32(p_k.y, hash_murmur3_one_32(p_k.x)))); }
	};
	struct LocateHit {
		int section = -1; // -1: outside the river
		float t = 0.0f;
		float n = 0.0f;
	};
	static constexpr int LOCATE_SHARDS = 16;
	static constexpr int LOCATE_SHARD_MAX = 8192; // entries; a full shard starts again (moving bodies' queries)
	struct LocateShard {
		Mutex mutex;
		uint64_t generation = 0; // the ReadBuild snapshot its answers belong to
		AHashMap<LocateKey, LocateHit, LocateKeyHasher> hits; // flat (keys and hits in one array): one probe, no node per entry
	};
	mutable LocateShard locate_memo[LOCATE_SHARDS];

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	// The falling-sheet shader (streaks riding the water, aeration, break-up), shared with PhysXWaterfalls3D.
	static String get_fall_shader_code();
	void set_widths(const PackedFloat32Array &p_widths);
	PackedFloat32Array get_widths() const { return widths; }
	void set_depths(const PackedFloat32Array &p_depths);
	PackedFloat32Array get_depths() const { return depths; }
	void set_default_width(float p_width);
	float get_default_width() const { return default_width; }
	void set_discharge(float p_discharge);
	float get_discharge() const { return discharge; }
	void set_rain_response(bool p_enable);
	bool get_rain_response() const { return rain_response; }
	float get_rain_discharge() const { return rain_discharge; }
	void set_flood_peak_ratio(float p_ratio) {
		flood_peak_ratio = MAX(p_ratio, 1.0f);
		_flood_marks_update();
		if (!build_pending) {
			_publish_build(); // the marks and the floodplain's width that the reads see
		}
	}
	float get_flood_peak_ratio() const { return flood_peak_ratio; }
	void set_flood_peak_day(int p_day) { flood_peak_day = CLAMP(p_day, 0, 364); }
	int get_flood_peak_day() const { return flood_peak_day; }
	// The last flood's high-water mark over a world point (WorldWater.high_water_at): x the surface (m, world), y the
	// days since its peak, z w the flow's direction then (unit x, z); (-INF, -1, 0, 0) off the river's floodplain.
	Vector4 get_high_water_at(const Vector3 &p_world_pos) const;
	void set_roughness(float p_roughness);
	float get_roughness() const { return roughness; }
	void set_max_slope(float p_slope);
	float get_max_slope() const { return max_slope; }
	void set_gradually_varied_flow(bool p_enabled);
	bool get_gradually_varied_flow() const { return gradually_varied_flow; }
	void set_bend_superelevation(bool p_enabled);
	bool get_bend_superelevation() const { return bend_superelevation; }
	void set_standing_waves(bool p_enabled);
	bool get_standing_waves() const { return standing_waves; }
	void set_snap_to_ground(bool p_snap);
	bool get_snap_to_ground() const { return snap_to_ground; }
	void set_ground_probe_height(float p_height);
	float get_ground_probe_height() const { return ground_probe_height; }
	void set_ground_probe_depth(float p_depth);
	float get_ground_probe_depth() const { return ground_probe_depth; }
	void set_ground_collision_mask(uint32_t p_mask);
	uint32_t get_ground_collision_mask() const { return ground_collision_mask; }
	void set_obstacle_collision_mask(uint32_t p_mask);
	uint32_t get_obstacle_collision_mask() const { return obstacle_collision_mask; }
	void set_step_length(float p_length);
	float get_step_length() const { return step_length; }
	void set_cross_segments(int p_segments);
	int get_cross_segments() const { return cross_segments; }
	void set_bank_margin(float p_margin);
	float get_bank_margin() const { return bank_margin; }
	void set_foam_persistence(float p_seconds);
	float get_foam_persistence() const { return foam_persistence; }
	void set_dissolved_organic_absorption(float p_per_metre);
	float get_dissolved_organic_absorption() const { return dissolved_organic_absorption; }
	void set_clarity(float p_metres);
	float get_clarity() const { return clarity; }
	// The dissolved organic matter's absorption (per metre at 650, 550, 450 nm) for an absorption p_a440 at 440 nm, and
	// the fine mineral wash load (kg/m3) that leaves water of that colour p_clarity metres of black disc visibility.
	static Vector3 dissolved_absorption_rgb(float p_a440);
	static float wash_load_for_clarity(float p_clarity, float p_a440);
	void set_carve(bool p_carve);
	bool get_carve() const { return carve; }
	void set_carve_depth(float p_depth);
	float get_carve_depth() const { return carve_depth; }
	void set_carve_bank_slope(float p_slope);
	float get_carve_bank_slope() const { return carve_bank_slope; }
	void set_carve_falloff(float p_falloff);
	float get_carve_falloff() const { return carve_falloff; }
	void set_carve_cell_size(float p_size);
	float get_carve_cell_size() const { return carve_cell_size; }
	void set_base_height_source(const NodePath &p_path);
	NodePath get_base_height_source() const { return base_height_source; }
	// The channel as height brushes for a terrain deformer, one per square tile
	// of p_tile_size m (world XZ) the river touches.
	Array get_carve_brushes(float p_tile_size = 64.0f) const;
	// Raster only: the sky and the sun's glitter on open water by the Fresnel term (water_raster_reflections.h).
	void set_raster_reflections(bool p_enabled) { raster_reflections = p_enabled; }
	bool get_raster_reflections() const { return raster_reflections; }
	void set_live_flow(bool p_enabled);
	bool get_live_flow() const { return live_flow; }
	// Banks and rocks the live water reached stay wet in the weather's contact wetness (WeatherMap3D).
	void set_contact_wetness(bool p_enabled);
	bool get_contact_wetness() const { return contact_wetness; }
	void set_live_domain_size(float p_size);
	float get_live_domain_size() const { return live_domain_size; }
	void set_live_grid_resolution(int p_n);
	int get_live_grid_resolution() const { return live_grid_resolution; }
	void set_wall_friction(float p_friction);
	float get_wall_friction() const { return wall_friction; }
	void set_flow_foam(float p_strength);
	float get_flow_foam() const { return flow_foam; }
	// White water where a body breaks the surface fast for its width (Froude-gated; slow wading makes none), carried
	// with the live flow: per second at full churn, 0 = none. docs/ideas/water.md "White water round bodies in the water".
	void set_body_foam(float p_rate);
	float get_body_foam() const { return body_contacts.foam_rate; }
	void set_flow_foam_persistence(float p_seconds);
	float get_flow_foam_persistence() const { return flow_foam_persistence; }
	void set_flow_foam_impact(bool p_enabled);
	bool get_flow_foam_impact() const { return flow_foam_impact; }
	void set_live_advected_ripples(bool p_enabled);
	bool get_live_advected_ripples() const { return live_advected_ripples; }
	void set_live_surface_waves(bool p_enabled);
	bool get_live_surface_waves() const { return live_surface_waves; }
	void set_live_surface_wave_strength(float p_strength);
	float get_live_surface_wave_strength() const { return live_surface_wave_strength; }
	void set_live_near_mesh_spacing(float p_spacing);
	float get_live_near_mesh_spacing() const { return live_near_mesh_spacing; }
	void set_live_damping(float p_damping);
	float get_live_damping() const { return live_damping; }
	void set_live_follow(const NodePath &p_path);
	NodePath get_live_follow() const { return live_follow; }
	// Where the live window is (world xz centre), and whether it runs.
	Vector2 get_live_center() const { return live_center; }
	bool is_live_running() const { return live_configured && live_solver.is_available(); }
	// A floating body pushing the live water (as PhysXWaterSurface3D::submit_sphere()).
	void submit_sphere(int p_owner, const Vector3 &p_world_pos, float p_radius, float p_strength = 1.0f);
	void clear_sphere(int p_owner);
	void set_mouth_target(const NodePath &p_path);
	NodePath get_mouth_target() const { return mouth_target; }
	void set_source_lake(const NodePath &p_path);
	NodePath get_source_lake() const { return source_lake; }
	void set_outlet_coefficient(float p_coefficient);
	float get_outlet_coefficient() const { return outlet_coefficient; }
	float get_outlet_discharge() const { return MAX(outlet_discharge, 0.0f); }
	float get_outlet_head() const { return outlet_head; }
	void set_mouth_blend(float p_blend);
	float get_mouth_blend() const { return mouth_blend; }
	// A river joining this one at p_world (its mouth) adds p_discharge downstream of there.
	void set_tributary(ObjectID p_river, const Vector3 &p_world, float p_discharge);
	void clear_tributary(ObjectID p_river);
	// Discharge (m^3/s) at a distance along the river, tributaries included.
	float get_discharge_at(float p_s) const;
	void set_bed_conductivity(float p_k);
	float get_bed_conductivity() const { return bed_conductivity; }
	void set_fall_min_height(float p_height);
	float get_fall_min_height() const { return fall_min_height; }
	void set_fall_exclusions(const PackedVector3Array &p_points);
	PackedVector3Array get_fall_exclusions() const { return fall_exclusions; }
	void set_fall_spray(bool p_enabled);
	bool get_fall_spray() const { return fall_spray; }
	void set_fall_mist(bool p_enabled);
	bool get_fall_mist() const { return fall_mist; }
	void set_fall_sound(bool p_enabled);
	bool get_fall_sound() const { return fall_sound; }
	void set_fall_sound_volume_db(float p_db);
	float get_fall_sound_volume_db() const { return fall_sound_volume_db; }
	void set_fall_mist_amount(float p_amount);
	float get_fall_mist_amount() const { return fall_mist_amount; }
	void set_fall_material(const Ref<ShaderMaterial> &p_material);
	Ref<ShaderMaterial> get_fall_material() const { return fall_material; }
	// Each waterfall: lip and impact (world), height, speeds, break-up length.
	Array get_waterfalls() const;
	void set_water_material(const Ref<ShaderMaterial> &p_material);
	Ref<ShaderMaterial> get_water_material() const { return water_material; }
	// A measured water type (water_types.h) written into the material's medium; 0 = Custom, the material's own.
	void set_water_type(int p_type);
	int get_water_type() const { return water_type; }
	float get_water_sighting_range() const;

	// Rebuild now (ground rays need the ground in the physics space).
	void rebuild();
	int64_t get_ground_edit_builds() const { return int64_t(ground_edit_builds); }
	// Water surface height at a world position, -INF off the river or where it's dry.
	float sample_height(const Vector3 &p_world_pos) const;
	// The place lookups of every river over the run: asked, refused by the river's outline, answered from memory, found in
	// the river; and the high water lookups asked and refused. For the benches: a river without an outline refuses nothing.
	static Dictionary get_lookup_counts();
	bool has_lookup_outline() const;
	// The water contract (WorldWater): this water's surface, -INF where it has none.
	float contract_water_height_at(const Vector3 &p_position) const override;
	bool contract_water_may_hold_in(const AABB &p_box) const override;
	// Height reads touch only the sections, the live grid (both changed on the main thread only), the transform and
	// the curve (baked here first) and the sharded locate memo, so they may run on workers while the main thread waits.
	bool contract_water_parallel_height_reads() const override;
	void contract_water_heights_at(const Vector3 *p_positions, int p_count, float *r_heights) const override;
	Vector3 contract_water_flow_at(const Vector3 &p_position) const override { return sample_flow(p_position); }
	Vector4 contract_water_high_water_at(const Vector3 &p_position) const override { return get_high_water_at(p_position); }
	void contract_water_disturb(uint64_t p_owner, const Vector3 &p_position, float p_radius, float p_strength) override;
	void contract_water_clear(uint64_t p_owner) override;
	Vector2 contract_water_sediment_at(const Vector3 &p_position) const override { return get_sediment_at(p_position); }
	Vector2 contract_water_sediment_deposit_at(const Vector3 &p_position) const override { return get_sediment_deposit_at(p_position); }
	void contract_water_add_sediment(const Vector3 &p_position, float p_mineral_kg_s, float p_ash_kg_s) override;
	void contract_water_add_sediment_mass(const Vector3 &p_position, float p_mineral_kg, float p_ash_kg) override;
	// The suspended load (kg/m3: x mineral, y ash) at a world position on the river; zero off it.
	Vector2 get_sediment_at(const Vector3 &p_world_pos) const;
	// What settled out of the load onto the bed there (kg/m2: x mineral, y ash), slack water by the banks and in pools.
	Vector2 get_sediment_deposit_at(const Vector3 &p_world_pos) const;
	void clear_sediment_deposit();
	// Depth-averaged water velocity (m/s, world) at a world position; zero off the river.
	Vector3 sample_flow(const Vector3 &p_world_pos) const;
	// Water depth (m) under a world position, <= 0 off the river.
	float sample_depth(const Vector3 &p_world_pos) const;
	// White water amount 0..1 at a world position.
	float sample_foam(const Vector3 &p_world_pos) const;
	float get_length() const;
	int get_section_count() const { return (int)sections.size(); }
	// One cross-section, for tools and tests: centre (world), width, surface (world y), mean speed, foam, cascade.
	Dictionary get_section(int p_index) const;

	PackedStringArray get_configuration_warnings() const override;
};
