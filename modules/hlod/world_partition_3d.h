/**************************************************************************/
/*  world_partition_3d.h                                                  */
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

#include "hlod_3d.h"
#include "world_cell.h"

#include "core/object/worker_thread_pool.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "scene/resources/mesh.h"
#include "scene/resources/packed_scene.h"

#include "modules/world/streaming_source_3d.h"

class Camera3D;
class GeometryInstance3D;

// Placed content streamed by cell (docs/ideas/world-partition.md, after Unreal's World Partition and Decima's
// streaming strategies). partition() bakes the HLOD stand-ins, then saves the node's children (the actors) into
// cell scenes under cell_path; the stand-ins stay. At run time each cell is loaded and instantiated on a worker while
// a view is inside its reach, and its actors are added to the tree a few at a time within frame_budget_usec. A
// cell's reach comes from what draws its actors (the switch distance of the stand-in they hang on, a mesh's own
// visibility end, a light's fade), so the originals are in whenever Godot would draw them; while a needed cell is not
// fully in, its stand-ins are held visible, so a view that jumps never sees a hole.
class WorldPartition3D : public HLOD3D {
	GDCLASS(WorldPartition3D, HLOD3D);

public:
	enum CellState {
		CELL_UNLOADED,
		CELL_LOADING, // on a worker
		CELL_READY, // instantiated, waiting for the main thread
		CELL_ADDING, // actors going into the tree
		CELL_LOADED,
		CELL_REMOVING, // actors leaving the tree
	};

private:
	String cell_path = "res://world_cells";
	bool streaming = true;
	real_t loading_range = 256.0;
	real_t lead_time = 2.0;
	real_t unload_hysteresis = 0.1;
	int max_loading_cells = 4;
	int frame_budget_usec = 1500;
	bool path_tracing_cells = true; // streamed actors get a TLAS partition per cell and BLAS prewarm
	bool fast_geometry = true; // partition keeps static meshes and bodies as data, not nodes
	bool stream_stand_ins = true; // partition streams every stand-in level but the top by its parent's grid
	real_t occluder_distance = 2048.0; // partition streams baked occluders within this; 0 keeps them all loaded
	Ref<ArrayMesh> stand_in_out; // what an unloaded stand-in draws: nothing (its node keeps its box)
	Array cells_data; // the partition's table, saved with the scene

	struct LoadJob {
		String file;
		bool requested = false; // the file is still being read by ResourceLoader's threaded load
		Ref<PackedScene> scene; // read, to instantiate on a worker
		Ref<WorldCell> geo; // the cell's data geometry, if any
		WorldCell::Spawn spawn; // what the worker needs to make its instances
		LocalVector<RID> instances; // made on the worker
		LocalVector<RID> bodies; // made on the worker, in no space yet
		Node *root = nullptr; // the instantiated cell, its actors detached into actors
		LocalVector<Node *> actors;
		WorkerThreadPool::TaskID task = WorkerThreadPool::INVALID_TASK_ID;
	};
	struct Cell {
		String file;
		Rect2 rect; // ground (x, z) in this node's space
		real_t reach = 0.0;
		int grid = 0;
		LocalVector<uint32_t> hold; // into holds: the stand-ins its actors hang on
		int actor_count = 0;
		bool stand_in = false; // a stand-in cell (stream_stand_ins)
		// Run time.
		CellState state = CELL_UNLOADED;
		LoadJob *job = nullptr;
		Node *root = nullptr; // in the tree while ADDING, LOADED, REMOVING
		LocalVector<Node *> pending; // actors still to add
		uint64_t wanted_frame = 0;
		real_t order = 0.0;
		bool active = false; // in active_cells
		int64_t rt_cell = -1; // path tracer partition id, unique in the process
		Ref<WorldCell> geo;
		LocalVector<RID> instances; // render instances of geo, in its order
		LocalVector<RID> bodies; // bodies of geo, in its order
		uint32_t bodies_in = 0; // how many have joined the physics space
		uint32_t stand_ins_in = 0; // stand-in cell: how many of geo's stand-in meshes are on their nodes
		uint32_t saved_stand_ins = 0; // during an editor save
	};
	struct HoldNode {
		int child = -1; // index under HLOD3D's "HLODCells"
		ObjectID id;
		Vector3 center; // its box centre in this node's space
		real_t reach = 0.0; // its begin plus margin: inside it the camera would see the originals
		bool resolved = false;
	};
	LocalVector<HoldNode> holds;
	uint32_t holds_prewarmed = 0; // holds resolved ahead of need, a slice a frame
	struct Grid {
		real_t size = 0.0;
		real_t reach_max = 0.0;
		HashMap<Vector2i, uint32_t> cells;
		LocalVector<uint32_t> overflow;
		real_t reach_min = 0.0;
		real_t slack = 0.0; // how far views may move before the grid is walked again
		LocalVector<StreamingView> cache_views; // where the views were when it was walked
		LocalVector<Pair<uint32_t, real_t>> cache; // the cells it wanted then, with their order
	};

	LocalVector<Cell> cells;
	LocalVector<Grid> grids;
	LocalVector<uint32_t> active_cells; // not UNLOADED
	bool built = false;
	Node3D *holder = nullptr; // internal child "WorldCells": the cells' roots
	HashMap<ObjectID, Vector2> held; // stand-in -> its own begin and begin margin
	uint64_t frame = 0;
	Vector3 view_last;
	Vector3 view_velocity;
	bool view_has_last = false;
	bool free_now = false; // being deleted: free on this thread
	bool held_saved = false; // editor save in progress: holds lifted

	// Stats.
	uint64_t last_usec = 0;
	uint64_t last_cpu_usec = 0; // this thread's CPU time in the last update (no preemption)
	uint64_t max_usec = 0;
	Dictionary max_phases;
	Dictionary phase_cpu_total; // per phase: summed thread CPU time since the stats were reset
	Dictionary phase_cpu_max; // per phase: its largest thread CPU time in one update
	uint64_t loads = 0;
	uint64_t unloads = 0;
	uint64_t held_frames = 0;
	uint64_t held_near_frames = 0;
	int held_near = 0;
	int actors_resident = 0;
	int fast_instances = 0;
	int fast_bodies = 0;
	int stand_ins_resident = 0; // streamed stand-in nodes drawing their mesh
	uint64_t resident_usec[3] = {}; // last load of every cell at once: instantiate+instances, add nodes, bodies
	int unsettled = 0; // wanted cells not fully in, last update

	struct Term {
		Vector2 center;
		real_t radius = 0.0;
		bool anywhere = false; // measured to the cell itself
	};
	void _actor_terms(Node *p_node, LocalVector<Term> &r_terms, bool &r_unbounded, HashSet<GeometryInstance3D *> &r_hold, AABB &r_aabb, bool &r_has_aabb) const;
	static void _hold_group(GeometryInstance3D *p_primary, HashSet<GeometryInstance3D *> &r_hold);

	Node3D *_get_holder();
	void _build_runtime();
	void _clear_runtime();
	Camera3D *_view_camera() const;
	void _update();
	void _start_load(uint32_t p_cell);
	static void _load_task(void *p_job);
	bool _advance_load(Cell &r_cell, bool p_block);
	LocalVector<String> abandoned; // threaded requests of cells dropped while read: claimed once done
	void _claim_abandoned(bool p_block);
	void _free_job(LoadJob *p_job);
	bool _step_add(Cell &r_cell);
	bool _step_remove(Cell &r_cell);
	void _set_holds(const HashSet<ObjectID> &p_hold);
	void _release_holds();
	void _tag_rt_cell(Node *p_actor, int64_t p_cell);
	HoldNode *_resolve_hold(uint32_t p_hold);
	static void _free_nodes_task(void *p_nodes);
	void _free_detached(LocalVector<Node *> &r_nodes);
	void _load_all_now();
	void _prepare_spawn(const Cell &p_cell, WorldCell::Spawn &r_spawn);
	void _free_rids(LocalVector<RID> &r_instances, LocalVector<RID> &r_bodies, int p_max);
	void _update_fast_transforms();
	void _update_fast_visibility();
	void _restore_scene(const Ref<PackedScene> &p_scene, Node3D *p_holder, Node *p_owner, int &r_restored);
	void _unload_all_now();
	void _swap_stand_ins(Cell &r_cell, uint32_t p_to); // stand-in meshes on (up to p_to) or off (down to p_to)

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	void set_cell_path(const String &p_path) { cell_path = p_path; }
	String get_cell_path() const { return cell_path; }
	void set_streaming(bool p_enable);
	bool is_streaming() const { return streaming; }
	void set_loading_range(real_t p_range) { loading_range = MAX(p_range, (real_t)0.0); }
	real_t get_loading_range() const { return loading_range; }
	void set_lead_time(real_t p_seconds) { lead_time = MAX(p_seconds, (real_t)0.0); }
	real_t get_lead_time() const { return lead_time; }
	void set_unload_hysteresis(real_t p_fraction) { unload_hysteresis = CLAMP(p_fraction, (real_t)0.0, (real_t)4.0); }
	real_t get_unload_hysteresis() const { return unload_hysteresis; }
	void set_max_loading_cells(int p_count) { max_loading_cells = MAX(p_count, 1); }
	int get_max_loading_cells() const { return max_loading_cells; }
	void set_frame_budget_usec(int p_usec) { frame_budget_usec = MAX(p_usec, 0); }
	int get_frame_budget_usec() const { return frame_budget_usec; }
	void set_path_tracing_cells(bool p_enable) { path_tracing_cells = p_enable; }
	bool is_path_tracing_cells() const { return path_tracing_cells; }
	void set_fast_geometry(bool p_enable) { fast_geometry = p_enable; }
	bool is_fast_geometry() const { return fast_geometry; }
	void set_stream_stand_ins(bool p_enable) { stream_stand_ins = p_enable; }
	bool is_stream_stand_ins() const { return stream_stand_ins; }
	void set_occluder_distance(real_t p_distance) { occluder_distance = MAX(p_distance, (real_t)0.0); }
	real_t get_occluder_distance() const { return occluder_distance; }
	// The actor a data body came from (a hit on fast geometry reports this node as the collider).
	String get_body_actor(RID p_body) const;
	void set_cells_data(const Array &p_cells);
	Array get_cells_data() const { return cells_data; }

	bool is_partitioned() const { return !cells_data.is_empty(); }
	Dictionary partition();
	Dictionary restore();
	// Run time: whether every cell some view needs is fully in (nothing held).
	bool is_settled() const;
	// Loads and adds every cell the views need now, blocking (a start or a fast travel behind a loading screen).
	void flush();
	void reset_streaming_stats();
	Dictionary get_streaming_stats() const;
	int get_cell_count() const { return cells_data.size(); }
	int get_cell_state(int p_cell) const;

	Callable _get_partition_button() { return Callable(this, "partition"); }
	Callable _get_restore_button() { return Callable(this, "restore"); }
};

VARIANT_ENUM_CAST(WorldPartition3D::CellState);
