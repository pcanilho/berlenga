/**************************************************************************/
/*  physx_live_water_3d.h                                                 */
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

#include "modules/world/world_contracts.h"
#include "live_water_gpu.h"
#include "water_raster_reflections.h"

#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "scene/3d/node_3d.h"
#include "scene/resources/material.h"
#include "scene/resources/mesh.h"

class MeshInstance3D;
class PhysicsDirectSpaceState3D;

// Live water over any ground (docs/ideas/water.md "Live water on terrain"): a square of shallow water that
// flows, fills hollows and floods, solved with virtual pipes (O'Brien and Hodgins 1995; Mei, Decaudin and Hu
// 2007) on the CPU over the ground's heights (measured by ray casts, so terrain, rocks and buildings all
// count). Water comes from sources, rain and add_water(), and leaves over the open edges and by soaking in.
// Drawn with the river's surface (clear water, shadows, foam where it runs fast).
class PhysXLiveWater3D : public Node3D, public WorldWaterProvider {
	GDCLASS(PhysXLiveWater3D, Node3D);

	Vector2 size = Vector2(64.0f, 64.0f);
	float cell_size = 0.5f;
	uint32_t ground_collision_mask = 0xFFFFFFFF;
	bool simulating = true;
	bool fill_enabled = false;
	float fill_height = 0.0f; // local y the area starts filled to (a pond, a reservoir behind a dam)
	Rect2 fill_rect; // local xz the fill is limited to; empty = the whole area
	PackedVector4Array sources; // local xyz, w = inflow (m^3/s)
	float source_radius = 1.0f;
	float rain_rate = 0.0f; // mm/h
	bool rain_from_weather = true;
	float infiltration_rate = 0.0f; // mm/h
	bool open_edges = true;
	float friction = 0.4f; // 1/s, on the pipes' flow
	float foam_speed = 2.5f; // m/s where white water starts
	bool raster_reflections = true;

	// Streaming (docs/ideas/water.md, "Live water over the whole world"): the area follows the camera (or
	// stream_follow) over the world in whole cells. Water it leaves behind sleeps in tiles (kept, drawn, not
	// stepped) and wakes when the area comes back; water flowing out over its edge falls asleep outside.
	bool streaming = false;
	NodePath stream_follow;
	int max_sleeping_tiles = 4096;
	static constexpr int SLEEP_TILE = 32; // cells per side of a sleeping tile
	struct SleepTile {
		LocalVector<float> ground; // local y, NAN = not measured yet
		LocalVector<float> depth;
		MeshInstance3D *mesh_instance = nullptr;
		Ref<ArrayMesh> mesh;
		bool mesh_dirty = true;
	};
	HashMap<Vector2i, SleepTile *> sleeping;
	Vector2i origin_cell; // world cell index of cell (0, 0) while streaming
	Transform3D placed_xform; // where streaming last put the node
	float sleeping_volume = 0.0f;
	LocalVector<Vector4> edge_out; // (cell x, z outside, volume, edge index) a step sends over the edge
	LocalVector<float> edge_ground; // local y just outside the window (NO_GROUND: a hole)
	LocalVector<float> edge_depth; // sleeping water just outside
	int _edge_index(int p_dir, int p_x, int p_z) const;
	void _stream_edges(PhysicsDirectSpaceState3D *p_space, bool p_measure);
	Vector3 _stream_center() const;
	void _stream_place(Vector2i p_origin);
	void _stream_shift(PhysicsDirectSpaceState3D *p_space, Vector2i p_origin);
	SleepTile *_sleep_tile(Vector2i p_tile, bool p_create);
	void _sleep_cell(Vector2i p_world_cell, float p_ground, float p_depth, bool p_add);
	void _update_sleep_meshes(int p_budget);
	void _clear_sleeping();
	float _measure_cell(PhysicsDirectSpaceState3D *p_space, int p_x, int p_z) const;

	// Solver state, cell (x, z) at index z * nx + x. Heights are local y.
	int nx = 0;
	int nz = 0;
	LocalVector<float> ground;
	LocalVector<float> depth;
	LocalVector<float> flux; // 4 per cell: +x, -x, +z, -z outflow (m^3/s)
	LocalVector<float> vel; // 2 per cell: x, z (m/s)
	LocalVector<float> foam;
	// Bodies in the water (submit_sphere()): per cell the height of body under the water's surface, which the
	// pipes count as water (Chentanez and Müller 2010, 6.1): a body moving in lifts the water in front of it and
	// leaves a hollow behind, and the water flows round it, volume kept.
	HashMap<int64_t, Vector4> bodies; // world centre, radius
	LocalVector<float> occupied;
	void _update_occupied();
	bool built = false;
	double time_left = 0.0;
	double water_time = 0.0;
	float volume_out = 0.0f; // m^3 lost over the edges since reset (for tests)
	float cost_ms = 0.0f; // the last physics tick's solver and mesh time

	MeshInstance3D *mesh_instance = nullptr;
	Ref<ArrayMesh> mesh;
	Ref<ShaderMaterial> water_material;
	WaterRasterReflections raster_reflection_state;

	void _allocate();
	void _measure_ground(PhysicsDirectSpaceState3D *p_space, bool p_keep_water);
	bool ground_update_pending = false;
	void _step(float p_dt);
	void _update_mesh();
	void _wet_ground();
	LocalVector<float> wet_cells;
	// Adds p_volume m^3 over the disc's cells with ground into p_dst (depth in m), as add_water() does.
	void _pour(const Vector3 &p_global, float p_volume, float p_radius, float *p_dst) const;

	// The solver on the GPU (physics/physx_3d/water/live_water_gpu; not while streaming): depth, vel and foam above
	// are then the CPU's copy of the GPU's water, read back a few ticks behind. What the CPU changes is sent with the
	// next tick: the ground and the whole state after a measure, the bodies, the sources' inflow, poured water.
	Ref<LiveWaterGPU> gpu;
	bool on_gpu = false;
	bool gpu_sync = false; // BERLENGA_LIVE_WATER_GPU_SYNC=1: wait for each tick's water (parity tests)
	bool gpu_send_ground = false;
	bool gpu_send_state = false;
	bool gpu_zero_flux = false;
	bool gpu_sent_bodies = false;
	uint64_t gpu_ticket = 0;
	uint64_t gpu_upload_ticket = 0; // reads older than the last state sent are dropped
	LocalVector<float> pending_add; // water poured since the last tick (m), GPU only
	bool pending_add_any = false;
	PackedFloat32Array inflow_sent;
	bool _gpu_tick(float p_dt_frame);
	float _rain_mm_per_hour() const;
	bool _cell_of(const Vector3 &p_global, int &r_x, int &r_z, float &r_fx, float &r_fz) const;

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	void set_size(Vector2 p_size);
	Vector2 get_size() const { return size; }
	void set_cell_size(float p_size);
	float get_cell_size() const { return cell_size; }
	void set_ground_collision_mask(uint32_t p_mask);
	uint32_t get_ground_collision_mask() const { return ground_collision_mask; }
	void set_simulating(bool p_enabled) { simulating = p_enabled; }
	bool is_simulating() const { return simulating; }
	void set_fill_enabled(bool p_enabled);
	bool get_fill_enabled() const { return fill_enabled; }
	void set_fill_height(float p_height);
	float get_fill_height() const { return fill_height; }
	void set_fill_rect(const Rect2 &p_rect);
	Rect2 get_fill_rect() const { return fill_rect; }
	void set_sources(const PackedVector4Array &p_sources) { sources = p_sources; }
	PackedVector4Array get_sources() const { return sources; }
	void set_source_radius(float p_radius) { source_radius = MAX(p_radius, 0.01f); }
	float get_source_radius() const { return source_radius; }
	void set_rain_rate(float p_rate) { rain_rate = MAX(p_rate, 0.0f); }
	float get_rain_rate() const { return rain_rate; }
	void set_rain_from_weather(bool p_enabled) { rain_from_weather = p_enabled; }
	bool get_rain_from_weather() const { return rain_from_weather; }
	void set_infiltration_rate(float p_rate) { infiltration_rate = MAX(p_rate, 0.0f); }
	float get_infiltration_rate() const { return infiltration_rate; }
	void set_open_edges(bool p_open) { open_edges = p_open; }
	bool get_open_edges() const { return open_edges; }
	void set_friction(float p_friction) { friction = MAX(p_friction, 0.0f); }
	float get_friction() const { return friction; }
	void set_foam_speed(float p_speed) { foam_speed = MAX(p_speed, 0.1f); }
	float get_foam_speed() const { return foam_speed; }
	void set_raster_reflections(bool p_enabled) { raster_reflections = p_enabled; }
	bool get_raster_reflections() const { return raster_reflections; }

	// Measure the ground again (after it changed) and start over.
	void reset();
	// Measure the ground again at the next physics tick, keeping the water (a dam or a wall removed, a crater blown).
	void update_ground() { ground_update_pending = true; }
	// A body (a sphere of a limb, a hull) pushing the water: kept until clear_sphere() or moved by calling again.
	void submit_sphere(int64_t p_owner, const Vector3 &p_world_pos, float p_radius);
	void clear_sphere(int64_t p_owner);
	// Pour p_volume m^3 over a disc of p_radius m round p_global (a burst pipe, a bucket, a wave over a wall).
	void add_water(const Vector3 &p_global, float p_volume, float p_radius = 1.0f);
	// Water depth (m) at a world point, 0 where dry or outside.
	float sample_depth(const Vector3 &p_global) const;
	// The water's surface height (world y) at a point, or the ground's where dry; NAN outside.
	float sample_height(const Vector3 &p_global) const;
	// The water contract (WorldWater): this water's surface, -INF where it has none.
	float contract_water_height_at(const Vector3 &p_position) const override;
	Vector3 contract_water_flow_at(const Vector3 &p_position) const override { return sample_flow(p_position); }
	void contract_water_disturb(uint64_t p_owner, const Vector3 &p_position, float p_radius, float p_strength) override;
	void contract_water_clear(uint64_t p_owner) override { clear_sphere(int64_t(p_owner)); }
	// Depth-averaged velocity (world, m/s) at a point.
	Vector3 sample_flow(const Vector3 &p_global) const;
	float get_total_volume() const;
	// Water asleep outside the streamed area (m^3).
	float get_sleeping_volume() const { return sleeping_volume; }
	int get_sleeping_tile_count() const { return sleeping.size(); }

	void set_streaming(bool p_enabled);
	bool is_streaming() const { return streaming; }
	void set_stream_follow(const NodePath &p_path) { stream_follow = p_path; }
	NodePath get_stream_follow() const { return stream_follow; }
	void set_max_sleeping_tiles(int p_count) { max_sleeping_tiles = MAX(p_count, 0); }
	int get_max_sleeping_tiles() const { return max_sleeping_tiles; }
	float get_volume_out() const { return volume_out; }
	float get_cost_ms() const { return cost_ms; }
	bool is_solving_on_gpu() const { return on_gpu; }
	Ref<ShaderMaterial> get_water_material() const { return water_material; }

	PhysXLiveWater3D();
	~PhysXLiveWater3D();
};
