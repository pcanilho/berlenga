/**************************************************************************/
/*  rock_field_3d.h                                                       */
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

#include "modules/world/streaming_source_3d.h"

#include "modules/world/world_exclusion_3d.h"

#include "rock_generator.h"
#include "rock_scans.h"
#include "rock_moss.h"

#include "modules/world/world_contracts.h"
#include "modules/world/world_walker_steps.h"

#include "core/math/random_pcg.h"
#include "core/object/worker_thread_pool.h"
#include "core/os/mutex.h"
#include "core/os/rw_lock.h"
#include "core/templates/safe_refcount.h"
#include "core/templates/hash_set.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "scene/3d/node_3d.h"
#include "scene/resources/multimesh.h"
#include "scene/resources/image_texture.h"
#ifndef NAVIGATION_3D_DISABLED
#include "scene/resources/3d/navigation_mesh_source_geometry_data_3d.h"
#include "scene/resources/navigation_mesh.h"
#endif

#include <atomic>

// Rain splash pedestals' column shapes: standing ones (under a stone), then empty ones (their stone toppled off).
static constexpr int RF_PEDESTAL_STANDING = 4;
static constexpr int RF_PEDESTAL_SHAPES = 6;

class TerrainGenerator3D;
class MultiMeshInstance3D;
class StaticBody3D;

// Rocks and stones over a TerrainGenerator3D's ground (docs/ideas/rocks.md), placed by the processes that put them
// there and shaped by RockGenerator for the rock type of each place:
// - rockfall: the generator's own fallen blocks (get_boulders: shadow-angle run-out, fall sorting);
// - scree: stones packed on the talus aprons by sequential deposition (Visscher and Bolsterli 1972), coarser at the toe;
// - glacial: boulders in the moraine till and the odd erratic of another rock;
// - river: cobbles in the channels, the bed's size set by what the flow can move (Shields, threshold channel; Parker
//   1978) and by downstream fining (Sternberg 1875), rounded by the distance from the head, imbricated upstream;
// - shore: shingle and boulders on lake and sea shores, the size from the beach slope (Bujan et al. 2019) and
//   larger under rock;
// - cliff: jointed blocks set into the steep rock in courses along the beds (Paris et al. 2020's tiled blocks).
// The rock type comes from rock_type, with soft_rock_type on the soft strata bands and erratic_rock_type for erratics;
// river stones carry the rock of their headwaters. Each layer streams in square cells round the follow target (or
// the camera) out to its radius; instances share one mesh per shape (MultiMesh), so one acceleration structure per
// shape serves every stone of it.
class RockField3D : public Node3D, public WorldCoverProvider, public WorldRecessProvider, public WorldFrostSortedProvider, public WorldCavesProvider {
	GDCLASS(RockField3D, Node3D);

public:
	// The cliff kit's pillars as boxes on the face (docs/ideas/rocks.md, "Cliff kit recess contract").
	struct KitBox {
		Vector3 surface; // the root on the face's fitted plane
		Vector3 up, along, out; // the fitted plane's up, strike and outward normal
		float half_up = 0.0f, half_along = 0.0f; // the segment's half height and the column's half width, on the face
		float front = 0.0f; // the pillar's front, from the root along out (m)
		float recess = 0.0f; // where the drawn face steps back to under it, from the root along out (m)
		float lean = 0.0f; // the column's own tilt about out (radians)
		int64_t column = 0, segment = 0;
		uint32_t cid = 0;
	};
	// A box as it is kept: a world holds over a million. The rest of the box follows from these (_kit_box).
	struct KitRecord {
		Vector3 surface;
		Vector2 slope; // the fitted plane's gradient: its up, strike and normal
		float half_up = 0.0f, half_along = 0.0f, front = 0.0f, recess = 0.0f;
		int32_t column = 0, segment = 0;
	};
	enum Layer {
		LAYER_ROCKFALL,
		LAYER_SCREE,
		LAYER_GLACIAL,
		LAYER_RIVER,
		LAYER_SHORE,
		LAYER_CLIFF,
		LAYER_TOR,
		LAYER_COAST,
		LAYER_LANDFORM, // hoodoos, limestone pavement (docs/ideas/rocks.md, landforms)
		// Ground detail (docs/ideas/ground-detail.md): the stones under min_size near the camera, as real instanced geometry
		// in three size classes, each drawn out to where it is still a few pixels tall. Off unless ground_detail is set.
		LAYER_DETAIL_PEBBLE, // 4 cm to min_size (to the scree's own smallest on talus)
		LAYER_DETAIL_GRAVEL, // 2 to 4 cm
		LAYER_DETAIL_FINE, // 1 to 2 cm
		LAYER_MAX,
	};

	struct Stone {
		Vector3 position; // instance origin
		Basis basis; // rotation and uniform scale
		float scale = 1.0f; // metres per unit (half the b axis)
		float ground = 0.0f; // ground height under it
		float film = 0.0f; // water film 0..1
		float footprint = 0.0f; // radius where it meets the ground
		float pedestal = 0.0f; // m of soil column it stands on (rain splash pedestals), 0 none; < 0 toppled off one
		uint32_t library = 0; // library key
		uint16_t variant = 0;
		uint16_t layer = 0;
	};

private:
	struct River {
		LocalVector<Vector3> points;
		LocalVector<float> widths, distance, discharge;
		RockGenerator::RockType head_type = RockGenerator::ROCK_GRANITE;
		Rect2 bounds;
	};
	struct RiverSeg {
		Vector2 a, f, side; // start (world xz), downstream and left unit vectors
		float len = 0.0f, w = 0.0f, d50 = 0.0f, s0 = 0.0f, phase = 0.0f;
		RockGenerator::RockType type = RockGenerator::ROCK_GRANITE;
	};
	struct RiverBed {
		float band = 0.0f; // 0..1 inside the bed
		float d50 = 0.0f; // the local median, m
		float silt = 0.0f; // 0..1 the fines draped over the bed in a pool
		Vector2 f, side;
		RockGenerator::RockType type = RockGenerator::ROCK_GRANITE;
	};

	struct Library {
		LocalVector<Ref<ArrayMesh>> meshes;
		LocalVector<Ref<ArrayMesh>> close; // close-up versions, built on demand near the target
		LocalVector<uint8_t> close_state; // 0 none, 1 building, 2 ready
		LocalVector<uint64_t> close_used; // usec the close-up mesh was last wanted
		LocalVector<Vector3> axes;
		LocalVector<float> bottom;
		LocalVector<PackedVector3Array> hulls;
		LocalVector<PackedFloat32Array> potholes; // a pothole slab's floors (x, y, z, r in its frame), for grinders
		LocalVector<Transform3D> caves; // a cave mouth's passage box (the unit cube through it, in its frame)
		// Bedrock forms (coast, landforms) collide by their own triangles: one shape per variant, cooked once and shared
		// by every instance (a fin is 30 to 150 thousand triangles).
		LocalVector<Ref<Shape3D>> trimesh;
		LocalVector<Ref<Shape3D>> convex; // the other stones': their hull, likewise one per variant, scaled by each stone
		// Surface samples (one per 0.06 units of the mesh) with their normals, for stone caps.
		LocalVector<LocalVector<Vector3>> cap_points, cap_normals;
	};

	// get_obstacles per placement cell: (x, ground y, z, footprint) and the stone's size, kept until a rebuild while they
	// fit OBSTACLE_BUDGET; past it the 512 m zones asked for longest ago go (_trim_obstacles), where the world cache
	// has them for the next query: without it nothing goes, as placing them again takes much longer.
	struct ObstacleCell {
		LocalVector<Vector4> obstacles;
		LocalVector<float> sizes;
		LocalVector<float> heights; // m over the ground, about the stone's top
	};
	HashMap<Vector3i, ObstacleCell> obstacle_cache;
	struct ObstacleZone {
		LocalVector<Vector3i> cells;
		uint64_t bytes = 0;
		uint64_t used = 0; // obstacle_query when last asked for
		bool ahead = false; // placed for a request_obstacles() whose caller has not read it yet
	};
	static constexpr uint64_t OBSTACLE_BUDGET = 16 * 1024 * 1024;
	static constexpr uint64_t OBSTACLE_AHEAD_QUERIES = 256; // how long a zone placed ahead waits for its caller
	HashMap<Vector3i, ObstacleZone> obstacle_zones; // of the cells in obstacle_cache
	// The world cache's pieces a zone was put together from, one for each query that found cells of it missing, and the
	// cells in each, in its order: what brings back a zone that went. No cell is in two of them.
	struct ObstacleSource {
		String name;
		LocalVector<Vector3i> cells;
		bool held = false; // its cells are in obstacle_cache
	};
	HashMap<Vector3i, LocalVector<ObstacleSource>> obstacle_sources;
	uint64_t obstacle_bytes = 0;
	uint64_t obstacle_query = 0;
	String _obstacle_name(const String &p_base, const LocalVector<Vector3i> &p_cells) const;
	static bool _obstacle_read(const ObstacleSource &p_source, HashMap<Vector3i, ObstacleCell> &r_got);
	void _obstacle_load(const String &p_base, LocalVector<Vector3i> &r_cells, LocalVector<ObstacleSource> &r_loaded, LocalVector<ObstacleSource> &r_new, HashMap<Vector3i, ObstacleCell> &r_got) const;
	bool _obstacle_over(const ObstacleSource &p_piece, const Rect2 &p_rect) const;
	bool _obstacle_known(const Vector3i &p_key) const;
	void _obstacle_take(ObstacleSource &p_piece, bool p_stored, const String &p_base, HashMap<Vector3i, ObstacleCell> &p_got);
	void _obstacle_back(const ObstacleSource &p_piece, bool p_read, HashMap<Vector3i, ObstacleCell> &p_got);
	void _obstacle_missing(const Rect2 &p_rect, LocalVector<Vector3i> &r_missing);
	void _keep_obstacles(const Vector3i &p_key, ObstacleCell &&p_cell);
	void _forget_obstacles();
	void _trim_obstacles();
	template <typename F>
	void _visit_obstacle_zones(const Rect2 &p_rect, F p_visit) const;
	// Calls p_visit(cell) for every kept cell over the rect, layer by layer.
	template <typename F>
	void _visit_obstacles(const Rect2 &p_rect, F p_visit);
	void _ensure_obstacles(const Rect2 &p_rect);
	// request_obstacles(): cells placed on a worker while frames go on.
	struct ObstacleRequest;
	static constexpr uint32_t OBSTACLE_REQUESTS = 4; // at a time
	LocalVector<ObstacleRequest *> obstacle_requests;
	LocalVector<ObstacleRequest *> obstacle_orphans; // dropped while queued: freed once their task has run
	HashSet<Vector3i> obstacle_waiting; // the cells of obstacle_requests
	static void _obstacle_request_job(void *p_job);
	void _obstacle_requests_finish();
	void _obstacle_requests_cancel();
	int64_t obstacles_version = 0; // Counts the rebuilds that emptied it: the plant fields share the stones they read until then.
	// get_obstacles places the cells it has not cached on the worker threads (p_job: an array of CoarseJob, placed
	// as the coarse tier places); a cell that asks for a shape library not built yet is placed again on the main
	// thread, as before, so the result is the same.
	static void _obstacle_place_job(void *p_job, uint32_t p_index);
	// The world cache's key for everything the obstacle cells read (world_cache.h): this field's and the generator's
	// stored properties, the generator's result and the drawn relief. False when some of it cannot be keyed (a script
	// ground stub, a relief provider without a key): then the cells are placed as before and not cached.
	bool _obstacle_cache_base(const TerrainGenerator3D *p_gen, String &r_base) const;

	struct Group {
		uint32_t library = 0;
		int variant = 0;
		Ref<MultiMesh> multimesh; // null for a cell's tiled grains (drawn by its tile placements)
		LocalVector<Transform3D> xforms;
		LocalVector<Color> custom;
		LocalVector<real_t> reach; // m: how far out the stone's surface reaches from its origin
		LocalVector<bool> near; // drawn by the close-up instance instead
		LocalVector<bool> broken; // replaced by a breakable copy (break_stone)
		LocalVector<uint32_t> shapes; // its shape owner in body, or NO_SHAPE; empty when none of them has one
		StaticBody3D *body = nullptr; // its cell's
		static constexpr uint32_t NO_SHAPE = UINT32_MAX;
		bool has_shape(uint32_t p_index) const { return p_index < shapes.size() && shapes[p_index] != NO_SHAPE; }
		int keep_min = 0; // its first records are stones the far tier draws past the radius: thinning keeps them
		// Far thinning's survivors widened so the field keeps its cover (far_widen): the scale its smaller stones (past
		// keep_min) are drawn at, and the visible count it was worked out for.
		float widen = 1.0f;
		int widen_want = -1;
	};

	// Ground detail tiles (docs/ideas/ground-detail.md, "Tiles of piles"): a square of a detail cell drawn as a placement
	// of a few tiles cut from the cell's own settled grains, every shape of a tile one MultiMesh whose path-traced BLAS
	// all its placements share. Its grains stay in the cell's groups (tiled), for the finer layers and the contacts.
	struct TilePlacement {
		Rect2 square;
		LocalVector<RID> instances; // one RenderingServer instance per shape of its tile
		LocalVector<Vector2i> members; // (group, index) of its grains in the cell's tiled groups
	};
	// A drawn MultiMesh of stones: a RenderingServer instance, not a node (a valley has tens of thousands, and a node's
	// own name, signals and children took as much memory again).
	struct GroupInstance {
		RID instance;
		Ref<MultiMesh> multimesh;
		Ref<Material> material;
		uint32_t library = UINT32_MAX; // none: a pedestal's soil columns
		float lod_scale = 1.0f; // the biggest stone's scale, by which the group's LOD is picked
		float vis_end = 0.0f, vis_margin = 0.0f; // m: how far it is drawn
	};
	struct Cell {
		LocalVector<GroupInstance> instances;
		float vis_end = 30.0f, vis_margin = 1.0f; // m: how far its groups are drawn
		LocalVector<Group> groups;
		LocalVector<Ref<MultiMesh>> tile_meshes;
		LocalVector<TilePlacement> tiles;
		Vector3i tile_block; // its block's shared tile set (tile_sets), when it holds one
		bool tile_set = false;
		StaticBody3D *body = nullptr;
		int stones = 0;
		float snow = -1.0f; // the pack's mean depth over the cell when it was laid (m), -1 not read
		float min_size = 0.0f; // a tail block: only its stones of at least this size (m; _tail_want)
		uint16_t mask = 0; // and the pebble cells of the block it holds (bit x + 4 z: those past the class's reach)
		LocalVector<float> standing; // its stones standing above the ground: x, z, ground, top, half axes x and z, yaw (WorldGround.stones_near)
	};

	NodePath generator_path;
	NodePath follow_target_path;
	NodePath terrain3d_path; // optional Terrain3D (by name, never bundled): cave holes are written into its control map
	void _terrain3d_hole(const Transform3D &p_box);
	int seed = 0;
	RockGenerator::RockType rock_type = RockGenerator::ROCK_GRANITE;
	RockGenerator::RockType soft_rock_type = RockGenerator::ROCK_LIMESTONE;
	RockGenerator::RockType erratic_rock_type = RockGenerator::ROCK_GRANITE;
	bool use_strata = true;
	int variants = 6;
	real_t detail = 1.0;
	real_t lichen_cover = 0.5;
	real_t moss_cover = 0.4;
	// Ground blending: the stone's foot eased into the ground under it (docs/ideas/rocks.md).
	bool ground_blend = true;
	// Coast forms (stacks, arches, platforms) get collision at any distance, so the sea's floor probe sees them.
	bool coast_collision = true;
	bool cave_mouths = false; // portal blocks set into limestone cliff feet, their passages opened as terrain holes; off until the entrance is meshed with the cave behind it
	bool mineral_glints = true;
	bool coast_seabed_dirty = false;
	void _remeasure_sea();
	real_t ground_blend_height = 0.45;
	Ref<ShaderMaterial> ground_material;
	// scans.cfg [stone] and [stone_variant] (load_scan_set): detail on the stones; per rock type from
	// [stone_<type>] and [stone_variant_<type>] where the set has them (the last row: the shared pair).
	RockScan stone_scans[RockGenerator::ROCK_MAX + 1][2];
	String scan_dir;
	bool cliff_kit = true; // tall joint-bounded pillars wrap the fluted 50 degree and steeper faces (fitted to each footprint)
	bool cliff_recess = true; // the drawn face steps back under the kit's pillars (WorldRecessProvider), so they are the wall
	// The kit's pillars as boxes on the face (docs/ideas/rocks.md, "Cliff kit recess contract"): one list per 8 m plan
	// square, by the square of each pillar's root, built on first use from the unrecessed face and kept until a
	// rebuild. The pillars laid and the recess the landscape reads come from the same boxes.
	mutable RWLock kit_lock;
	mutable HashMap<Vector2i, LocalVector<KitRecord>> kit_cache;
	// Past KIT_BUDGET the zones (4 x 4 squares, as the world cache stores them) read longest ago go. A zone goes only
	// when all its squares are those of one entry of the world cache, and comes back from that entry: the pillars laid
	// from its boxes stay as they are when the drawn relief changes later, so the boxes do too.
	struct KitZone {
		uint64_t bytes = 0;
		uint32_t base = KIT_NO_BASE; // in kit_bases
		SafeNumeric<uint64_t> used; // kit_clock when last read (set under the read lock)
		KitZone() {}
		KitZone(const KitZone &p_other) :
				bytes(p_other.bytes), base(p_other.base), used(p_other.used.get()) {} // HashMap copies what it is given.
	};
	static constexpr uint32_t KIT_NO_BASE = UINT32_MAX; // not in the world cache, or of more than one entry
	static constexpr uint64_t KIT_BUDGET = 16 * 1024 * 1024;
	mutable LocalVector<String> kit_bases; // the bases (_kit_base_get) squares were read or stored under
	mutable HashMap<Vector2i, uint32_t> kit_gone; // the zones that went, and their base
	mutable HashMap<Vector2i, KitZone> kit_zones;
	mutable uint64_t kit_bytes = 0;
	mutable uint64_t kit_clock = 0; // counts the times squares were added
	void _kit_keep(const Vector2i &p_square, const LocalVector<KitRecord> &p_records, uint32_t p_base) const; // these three under kit_lock
	uint32_t _kit_base_index(const String &p_base) const;
	void _kit_trim() const;
	bool _kit_load(const String &p_base, const Vector2i &p_zone, HashMap<Vector2i, LocalVector<KitRecord>> &r_squares) const;
	// Holds kit_lock for reading with every one of the squares in kit_cache, or, when the kit can't be built now (no
	// ground yet, reset meanwhile), those there are.
	struct KitHold {
		const RockField3D *field;
		KitHold(const RockField3D *p_field, const TerrainGenerator3D *p_gen, const Rect2i &p_squares);
		~KitHold() { field->kit_lock.read_unlock(); }
	};
	uint32_t kit_epoch = 0; // counts resets: a square built across one is dropped
	ObjectID kit_generator; // set on the main thread: the recess is read from mesh workers
	void _kit_square(const TerrainGenerator3D *p_gen, const Vector2i &p_square, LocalVector<KitRecord> &r_records) const;
	bool _kit_ensure(const TerrainGenerator3D *p_gen, const Rect2i &p_squares) const; // false: not now
	void _kit_reset(bool p_notify);
	// The kit's squares in the world cache (world_cache.h): zones of 4 x 4 squares (32 m) under a key of what the kit
	// reads (the generator's result, the drawn relief, cliff_block_max_slope, cliff_recess). The relief and the
	// generator part is worked out on the main thread after each change (relief_changed, the generator's changing,
	// a reset); a square asked for while it is stale is built and not stored.
	mutable Mutex kit_base_mutex;
	String kit_base; // empty: not cacheable (a script relief, the cache off)
	uint32_t kit_base_for = 0; // the serial kit_base was worked out at
	mutable SafeNumeric<uint32_t> kit_base_serial; // counts changes to what the kit reads
	bool kit_base_queued = false;
	ObjectID kit_base_gen; // the generator whose changing signal marks the base stale
	mutable HashSet<Vector2i> kit_zones_tried; // under kit_lock: zones looked up in the world cache this epoch
	mutable SafeNumeric<uint64_t> kit_stats[3]; // squares built, squares loaded from the world cache, usec building
	void _kit_base_stale();
	void _kit_base_update();
	bool _kit_base_get(String &r_base) const;
	String _kit_zone_name(const String &p_base, const Vector2i &p_zone) const;
	void _on_kit_generator_changing();
	real_t cliff_block_max_slope = 88.0; // the wall's block courses up to this face angle (76: the courses before 25 Nov)
	mutable Ref<ShaderMaterial> auto_ground; // the landscape's TerrainMaterial3D when ground_material is unset
	mutable bool auto_ground_found = false;
	Ref<ShaderMaterial> _ground_source() const;
	void _apply_ground(const Ref<ShaderMaterial> &p_material) const;
	bool layer_enabled[LAYER_MAX] = { true, true, true, true, true, true, true, true, true, true, true, true };
	real_t layer_density[LAYER_MAX] = { 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0 };
	// The detail layers' radii are set from the camera (_update_detail_radii) while ground_detail is on.
	real_t layer_radius[LAYER_MAX] = { 600.0, 60.0, 300.0, 120.0, 100.0, 500.0, 900.0, 900.0, 900.0, 20.0, 10.0, 5.0 };
	// Ground detail (docs/ideas/ground-detail.md): opt-in, an experiment.
	bool far_thinning = true; // scatter layers thin out over the outer half of their radius (_update_thinning)
	bool lod_clusters = true; // a cell's big shape groups split into clusters with their own LODs (_coarse_pack)
	bool rt_instanced_cells = false; // cell stone groups path traced as instances of their shape, not a merged BLAS
	bool far_widen = true; // thinning's survivors grow (to 1.6x) to keep the stone cover of the records dropped
	// Far tier (docs/ideas/rocks.md, "Far rocks"): past a layer's radius its big stones and the landmarks are drawn on
	// to far_radius, from blocks of FAR_BLOCK x FAR_BLOCK cells placed exactly as the near cells would be.
	real_t far_radius = 4000.0; // m (0: off)
	real_t far_min_size = 2.0; // m, the stone's longest axis
	bool ground_detail = true;
	real_t ground_detail_pixels = 3.0; // a class is drawn out to where its mean stone is this many pixels tall
	int ground_detail_reference_height = 0; // px; 0: the viewport's own height
	real_t ground_detail_max_radius = 40.0; // m
	int ground_detail_max_per_cell = 40000;
	bool ground_detail_tiles = true; // tiles of piles: squares of settled grains drawn as reused tiles
	// Detail culling per stone (docs/ideas/ground-detail.md, "Big stones past the reach"): past the pebble class's reach
	// its cells hold only the stones still ground_detail_pixels tall there, out to where the biggest one is.
	bool ground_detail_tail = true;
	real_t detail_pixel = 0.0; // the angle of one pixel (rad), from _update_detail_radii
	real_t detail_tail_radius = 0.0; // m; 0 off
	// Tail blocks: TAIL_BLOCK x TAIL_BLOCK pebble cells in one (fewer instances and draw calls), keyed (LAYER_MAX, block
	// x, block z) in tail_cells and detail_jobs, each pebble cell's stones placed exactly as that cell places them.
	static constexpr int TAIL_BLOCK = 4;
	HashMap<Vector3i, Cell> tail_cells;
	static bool _is_tail(const Vector3i &p_key) { return p_key.x == LAYER_MAX; }
	real_t _key_size(const Vector3i &p_key) const { return _is_tail(p_key) ? _cell_size(LAYER_DETAIL_PEBBLE) * TAIL_BLOCK : _cell_size(Layer(p_key.x)); }
	Rect2 _key_rect(const Vector3i &p_key) const {
		const real_t ks = _key_size(p_key);
		return Rect2(p_key.y * ks, p_key.z * ks, ks, ks);
	}
	bool _tail_want(const Vector3i &p_key, const Vector3 &p_center, float &r_min_size, uint16_t &r_mask, float *r_cell_min = nullptr) const;
	void _free_tail_blocks();
	uint64_t tile_stats[3] = {}; // tiles cut, placements, grains drawn by placements
	mutable SafeNumeric<uint64_t> frost_stones; // ground detail placed by frost sorting
	mutable SafeNumeric<uint64_t> rubble_stones; // and by frost shattering on cold slopes (frost_rubble)
	mutable SafeNumeric<uint64_t> runoff_stones[2]; // ground detail placed by storm runoff: channel lag, fan spread
	mutable SafeNumeric<uint64_t> pedestal_stones[3]; // stones on bare soil under rain: on a pedestal, toppled off one; columns drawn
	mutable SafeNumeric<uint64_t> wear_stones[3]; // ground detail placed by worn ground: trail armour, shoulders, rooting
	mutable SafeNumeric<uint64_t> tile_skips[5]; // squares left single: few grains or a hole, coarse stones, bent ground, no match, total
	static bool _is_detail(int p_layer) { return p_layer >= LAYER_DETAIL_PEBBLE && p_layer <= LAYER_DETAIL_FINE; }
	bool _layer_on(int p_layer) const { return layer_enabled[p_layer] && (ground_detail || !_is_detail(p_layer)); }
	void _detail_sizes(Layer p_layer, real_t p_upper, float &r_d1, float &r_d2) const;
	void _update_detail_radii();
	Vector3 _detail_center() const;
	// The far hand-over (docs/ideas/ground-detail.md, "Seamless far edge"): each detail class's cover of the ground in
	// two maps round the camera (1 m and 8 m texels), handed to the ground material (TerrainMaterial3D
	// set_ground_cover), which draws the grains' aggregate look past where each class's real stones stop.
	static constexpr int COVER_N = 256;
	struct FrostClimate {
		bool on = false; // the climate was read
		bool sort = false; // frost sorting runs (frost_sorting, and wet enough)
		bool rubble = false; // frost-shattered stones on cold soil (frost_rubble)
		float maat = 99.0f; // mean annual air at the reference height, C
		float lapse = 5.5f; // K/km, the year's mean
		float july = 99.0f; // the warmest month's mean air at the reference height, C
		float lapse_july = 5.5f; // K/km
		float reference = 0.0f; // m
		float wet = 0.0f; // 0..1 from the year's precipitation
		bool any = false; // the sorting gate is open somewhere over the job's cell (its squares are not tiled)
		bool rubble_any = false; // and the rubble's
	};
	// Bare soil under rain (docs/ideas/ground-detail.md, "Rain splash pedestals"): read on the main thread for a
	// detail job from the weather's climate, the terrain's precipitation pattern and the burn scars.
	struct RainClimate {
		bool on = false;
		float precip = 0.0f; // mm a year at the cell (the climate's times the orographic factor)
		float climate_precip = 0.0f; // the climate's own mm a year (read on the main thread)
		float bare = 0.0f; // 0..1 of the soil bare of plants from the climate's dryness
		float burn[9] = {}; // 0..1 bare from a recent fire, on a 3 x 3 grid over the cell (corners and middles)
		Rect2 rect;
		bool any = false;
		float burn_at(float p_x, float p_z) const;
	};
	// The snowpack over a detail cell (docs/ideas/ground-detail.md, "Stones through snow"): the WorldSnow depth read on
	// the main thread on a 5 x 5 grid (corners, quarters, middle), for the workers.
	struct SnowPack {
		float depth[25] = {}; // m
		Rect2 rect;
		float mean = 0.0f;
		bool any = false; // snow somewhere over the cell
		float at(float p_x, float p_z) const;
	};
	struct CoverJob {
		const RockField3D *field = nullptr;
		const TerrainGenerator3D *gen = nullptr;
		int level = 0;
		Vector2 origin; // world xz of texel (0, 0)'s corner
		float texel = 1.0f;
		float sizes[3][2] = {}; // each class's shore sizes (m)
		float scree_sizes[3][2] = {}; // and talus sizes (m)
		float scree_dmin = 0.15f;
		bool shore = true;
		bool scree = true;
		bool river = true;
		LocalVector<RiverSeg> river_segs; // the river beds under the map
		FrostClimate frost; // frost-sorted ground's borders
		RainClimate rain; // stones on bare soil
		PackedByteArray data; // RGBA8: pebble, gravel and fine cover (0..0.5 as 0..255), rock type (x 32)
		WorkerThreadPool::TaskID task = WorkerThreadPool::INVALID_TASK_ID;
	};
	bool ground_cover = true;
	bool detail_rivers = true; // ground detail on the river beds
	bool ground_wear = true; // ground detail worn by game trails and turned by boar rooting (WorldStand)
	bool frost_sorting = true; // frost-sorted circles and stripes of stones on cold, wet, gentle soil (WorldWeather climate)
	bool frost_rubble = true; // frost-shattered angular stones in the fines of cold soil where it does not sort
	bool desert_varnish = true; // rock varnish on old stones in dry climates (the weather's precipitation)
	float varnish_amount = 0.0f; // the materials' varnish now (0 humid .. 1 arid)
	double varnish_clock = 0.0;
	float _varnish_from_climate() const;
	void _update_varnish(bool p_force);
	// Karst sinks and springs (WorldCaves; docs/ideas/rocks.md, "Stream sinks and springs"): laid on first ask from
	// the generator's raw river network and the field's rock types, dropped with the generator's result.
	bool karst = true;
	mutable Mutex karst_lock;
	mutable bool karst_ready = false;
	mutable LocalVector<WorldSwallet> karst_sinks;
	mutable LocalVector<WorldResurgence> karst_springs;
	void _prepare_karst() const;
	void _karst_reset(bool p_notify);
	bool block_fields = true; // frost-shattered block fields (felsenmeer) on cold, gentle, thin-soiled ground above the tree line
	bool runoff_gravel = true; // a coarse lag in the terrain's rill and gully floors, fine grains on their fans
	bool snow_burial = true; // stones under the snowpack are left out of the ground detail
	float snow_check = 0.0f; // s to the next look at the pack over the laid cells
	mutable SafeNumeric<uint64_t> snow_buried; // detail stones left under the snow
	void _snow_pack(const Rect2 &p_rect, SnowPack &r_snow) const;
	void _update_snow_cells(double p_delta);
	bool rain_pedestals = true; // stones on bare soil stand on columns the rain splash left round them
	void _rain_climate(const Rect2 &p_rect, RainClimate &r_rain) const;
	// Any thread: the bare, erodible soil's share at a point (0..1: the stones lying on it), and the soil the splash
	// has taken off round them (m, r_depth).
	float _rain_soil(const TerrainGenerator3D *p_gen, const RainClimate &p_rain, const Vector3 &p_at, float &r_depth) const;
	Ref<ArrayMesh> pedestal_meshes[RF_PEDESTAL_SHAPES]; // standing columns, then empty ones (their stone toppled)
	Ref<ShaderMaterial> pedestal_material;
	void _pedestal_resources();
	Ref<ImageTexture> cover_tex[2];
	Vector2 cover_origin[2];
	bool cover_valid[2] = {};
	uint32_t cover_climate = 0; // the season climate the maps were built under (0 none): a new one rebuilds them
	CoverJob *cover_job = nullptr;
	// A CPU copy of each cover map for WorldGround.coarse_cover_at (any thread; swapped under the lock).
	PackedByteArray cover_data[2];
	mutable Mutex cover_data_mutex;
	static void _cover_task(void *p_job);
	static void _cover_fill(CoverJob *p_job);
	void _update_cover(bool p_wait);
	void _cover_finish(bool p_wait);
	void _push_cover();
	void _clear_cover();
	struct DetailSeed {
		Vector2 xz;
		float centre;
		float r;
	};
	void _detail_seeds(Layer p_layer, const Rect2 &p_rect, LocalVector<DetailSeed> &r_seeds) const;
	// Ground detail cells are placed on worker threads (docs/ideas/ground-detail.md, "Stage 2"): the main thread
	// snapshots what the placement reads (the shape libraries and the coarser stones the grains rest against), a
	// worker places the grains and packs each shape's MultiMesh records, and the main thread adds the result.
	struct DetailGroup {
		uint32_t library = 0;
		int variant = 0;
		bool tiled = false; // grains drawn by tile placements (no MultiMesh of its own)
		Vector<float> buffer; // MultiMesh records: 3x4 transform, custom data
		LocalVector<Transform3D> xforms;
		LocalVector<Color> custom;
		LocalVector<real_t> reach;
		LocalVector<int> place; // tiled: the placement of each grain
	};
	struct DetailTileShape {
		uint32_t library = 0;
		int variant = 0;
		Vector<float> buffer; // tile-space records
		int count = 0;
	};
	struct DetailTile {
		LocalVector<DetailTileShape> shapes;
	};
	// A square's grains as a tile: what it is matched by, and its grains in tile space (centre on the plane, y up).
	struct TileSquare {
		LocalVector<uint32_t> idx; // its grains on the ground (those resting on a coarser grain are left single)
		Transform3D frame; // tile space (centre on its plane, y the plane's normal) to world
		Plane plane;
		float lsize = 0.0f, lsd = 0.0f, film = 0.0f, mix = 1.0f; // mean and spread of its grains' log size, its wetness, the share of its first rock
		uint32_t sig = 0, order = 0;
		Rect2 rect;
		int level = 0; // 0: a quarter of the cell across (finer levels: smaller squares)
		int fail = 0; // why it is not a tile: 1 few grains or a hole, 2 a coarse stone, 3 bent ground
		bool ok = false;
	};
	// Tiles shared across cells (docs/ideas/ground-detail.md, "Tiles shared across cells"): one set per block of
	// TILE_BLOCK x TILE_BLOCK detail cells, squares sampled over the block placed alone without the coarse stones round
	// them (a function of the block alone), thinned to a few per kind of ground; each candidate's MultiMesh built when a
	// placement first takes it; freed when the block's last cell goes.
	struct TileCut {
		DetailTile tile;
		LocalVector<Stone> stones; // tile space
		uint32_t sig = 0;
		float lsize = 0.0f, lsd = 0.0f, film = 0.0f, mix = 1.0f;
		int count = 0;
		int level = 0;
		int requests = 0; // placements that asked for it (main thread)
		LocalVector<Ref<MultiMesh>> mms; // per shape, once used
		LocalVector<RID> mats;
	};
	struct TileSet {
		LocalVector<TileCut> cuts;
		int users = 0; // cells holding it, and jobs reading it
	};
	static constexpr int TILE_BLOCK = 16; // cells across
	static constexpr int TILE_SAMPLES = 256; // squares sampled over a block for its set (16 x 16 parts)
	static constexpr int TILE_TRIES = 8; // hashed tries per part for a square with grains
	static constexpr int TILE_CHOICES = 2; // matching shared tiles a square picks from
	static constexpr int TILE_MIN_USES = 3; // a shared tile is built from its third placement on
	HashMap<Vector3i, TileSet *> tile_sets;
	HashSet<Vector3i> tile_set_pending; // a job is cutting it
	Vector3i _tile_block(const Vector3i &p_key) const {
		return Vector3i(p_key.x, Math::floor(real_t(p_key.y) / TILE_BLOCK), Math::floor(real_t(p_key.z) / TILE_BLOCK));
	}
	void _tile_set_release(const Vector3i &p_block);

	void _tile_squares(const TerrainGenerator3D *p_gen, int p_layer, const Rect2 &p_rect, int p_n, const LocalVector<Stone> &p_stones, const LocalVector<DetailSeed> &p_seeds, TileSquare *r_sq) const;
	void _tile_cut(const TerrainGenerator3D *p_gen, const LocalVector<Stone> &p_stones, const TileSquare &p_sq, const HashMap<uint32_t, Library *> &p_libs, uint32_t p_seed, DetailTile &r_tile) const;
	struct DetailPlacement {
		int tile = 0;
		bool shared = false; // tile: a cut of the block's shared set
		Rect2 square;
		Transform3D xform; // tile space to world
		Plane plane; // the ground under it
	};
	// Worn ground read from WorldStand (docs/ideas/ground-detail.md, "Game trails and boar rooting"): per corner of a
	// 0.25 m grid, (trail wear, shoulder, rooting freshness), each 0..1. Sampled on the main thread (the stand's reads
	// are not safe against its writes and may call scripts) and read by _place on the worker.
	struct StandWear {
		Rect2 rect;
		real_t step = 0.25;
		int nx = 0, nz = 0;
		LocalVector<Vector3> v;
		bool any = false;
		Vector3 at(real_t p_x, real_t p_z) const;
		Vector3 max_in(const Rect2 &p_rect) const; // each component's largest over the rect
	};
	void _sample_wear(const Rect2 &p_rect, StandWear &r_wear) const;
	// Frost-sorted patterned ground (docs/ideas/ground-detail.md, "Frost-sorted patterned ground"): the climate a
	// detail job reads, from WorldWeather's season climate on the main thread.
	void _frost_climate(const Rect2 &p_rect, FrostClimate &r_frost) const;
	void _frost_climate_with(const TerrainGenerator3D *p_gen, const Rect2 &p_rect, FrostClimate &r_frost, bool p_any) const;
	// The drawn ground's relief over the heightfield (WorldGround.relief_at: Landscape3D's cliff and bank relief), sampled
	// on the main thread for a detail job: no tile is cut over it.
	struct ReliefGrid {
		Vector2 origin;
		real_t step = 0.25;
		int nx = 0, nz = 0;
		LocalVector<float> h;
		bool any = false;
		float max_in(const Rect2 &p_rect) const; // the largest |height| over the rect
	};
	void _sample_relief(const Rect2 &p_rect, ReliefGrid &r_relief) const;
	float _frost_gate(const TerrainGenerator3D *p_gen, const FrostClimate &p_frost, const Vector3 &p_at, Vector3 &r_normal) const;
	float _rubble_gate(const TerrainGenerator3D *p_gen, const FrostClimate &p_frost, const Vector3 &p_at, Vector3 &r_normal) const;
	struct DetailJob {
		RockField3D *field = nullptr;
		StandWear wear;
		FrostClimate frost;
		RainClimate rain;
		SnowPack snow;
		LocalVector<float> standing; // the cell's stones above the ground, 7 floats each (Cell.standing)
		LocalVector<float> pedestals[RF_PEDESTAL_SHAPES]; // soil columns per shape: 12 floats each (MultiMesh 3D)
		ReliefGrid relief;
		Vector3i key;
		TerrainGenerator3D *gen = nullptr;
		HashMap<uint32_t, Library *> libs;
		LocalVector<DetailSeed> seeds;
		LocalVector<DetailGroup> groups;
		LocalVector<DetailTile> tiles;
		LocalVector<DetailPlacement> placements;
		Vector3i block;
		TileSet *set = nullptr; // the block's shared tiles (held: users), or
		TileSet *new_set = nullptr; // cut by this job
		bool pending_owner = false; // it put the block in tile_set_pending
		float min_size = 0.0f; // a tail block's (Cell.min_size, Cell.mask)
		uint16_t mask = 0;
		float cell_min[16] = {}; // and each of its cells' own smallest stone
		int stones = 0;
		std::atomic<int> state{ 0 }; // 0 queued, 1 running, 2 dropped before it ran (it then returns at once)
		WorkerThreadPool::TaskID task = WorkerThreadPool::INVALID_TASK_ID;
	};
	HashMap<Vector3i, DetailJob *> detail_jobs;
	LocalVector<DetailJob *> detail_orphans; // dropped while queued: freed once their task has run (_detail_reap)
	void _detail_reap(bool p_wait); // also the coarse orphans
	bool detail_threads = true;
	std::atomic<bool> detail_abort{ false }; // _detail_cancel: running jobs stop at their next check
	void _detail_prepare(DetailJob &r_job);
	void _tile_set_adopt(DetailJob &r_job);
	void _tile_set_drop(DetailJob &r_job);
	void _detail_compute(DetailJob &r_job);
	void _detail_tiles(DetailJob &r_job, LocalVector<Stone> &r_stones, LocalVector<int> &r_place) const;
	void _split_tile(Cell &r_cell, uint32_t p_index, bool p_force = false, real_t p_vis = -1.0, real_t p_margin = -1.0);
	static void _detail_job(void *p_job);
	void _detail_commit(DetailJob &r_job);
	void _detail_finish(bool p_wait, real_t p_budget_msec);
	void _detail_cancel();
	// The coarse layers' cells are placed on worker threads too while streaming (cell_threads): a worker places the
	// cell's stones and packs each shape's MultiMesh records, reading the shape libraries under library_lock; a shape
	// not built yet is noted (missing) and the job is dropped, to be placed again once the main thread has built it.
	// The main thread takes out stones on holes and broken ones, adds the MultiMeshes and the collision.
	struct CoarseGroup : DetailGroup {
		LocalVector<uint32_t> members; // stone indices
		int big = 0; // its first records at least far_min_size (they lead while the far tier is on)
	};
	struct CoarseJob {
		RockField3D *field = nullptr;
		Vector3i key;
		TerrainGenerator3D *gen = nullptr;
		LocalVector<Stone> stones;
		LocalVector<CoarseGroup> groups;
		LocalVector<uint32_t> missing; // shape libraries the placement asked for that are not built
		LocalVector<Transform3D> holes; // cave holes the placement made, cut on the main thread (_apply_holes)
		std::atomic<int> state{ 0 }; // 0 queued, 1 running, 2 dropped before it ran (it then returns at once)
		WorkerThreadPool::TaskID task = WorkerThreadPool::INVALID_TASK_ID;
	};
	struct ObstacleRequest {
		RockField3D *field = nullptr;
		TerrainGenerator3D *gen = nullptr;
		String base; // the world cache's key for what the cells read; empty: not cached
		LocalVector<Vector3i> cells; // still to place
		bool looked = false; // the world cache was asked
		LocalVector<ObstacleSource> loaded, placed; // its pieces of the world cache: read, and to be stored
		LocalVector<ObstacleSource> went; // pieces of zones that went, to be read back (held: that worked)
		HashMap<Vector3i, ObstacleCell> got;
		uint32_t counted = 0; // of got, in the counters
		LocalVector<uint32_t> missing; // shape libraries asked for that are not built
		LocalVector<Transform3D> holes; // (as CoarseJob.holes)
		SafeFlag cancel;
		std::atomic<int> state{ 0 }; // as CoarseJob.state
		WorkerThreadPool::TaskID task = WorkerThreadPool::INVALID_TASK_ID;
	};
	void _obstacle_cell(const LocalVector<Stone> &p_stones, ObstacleCell &r_cell) const;
	HashMap<Vector3i, CoarseJob *> coarse_jobs;
	LocalVector<CoarseJob *> coarse_orphans; // dropped while queued: freed once their task has run (_detail_reap)
	void _apply_holes(const LocalVector<Transform3D> &p_holes);
	bool cell_threads = true;
	mutable Mutex library_lock; // libraries: workers look shapes up, the main thread adds them
	bool _coarse_place(CoarseJob &r_job);
	void _coarse_pack(const Vector3i &p_key, const LocalVector<Stone> &p_stones, LocalVector<CoarseGroup> &r_groups);
	static void _coarse_job(void *p_job);
	void _coarse_commit(const Vector3i &p_key, LocalVector<Stone> &p_stones, LocalVector<CoarseGroup> &p_groups);
	void _coarse_finish(bool p_wait, real_t p_budget_msec);
	void _coarse_cancel();
	struct LibraryBuild;
	HashMap<uint32_t, LibraryBuild *> library_builds; // started by streaming cells, keyed by every key they build
	bool library_async = false; // while streaming: a missing library is started on workers, the cell waits
	int stream_coarse_wanted = -1; // the coarse layers' wanted cells at the last streaming pass (-1: none yet)
	bool library_pending = false; // the cell being placed asked for a library not built yet
	LibraryBuild *_start_libraries(const LocalVector<uint32_t> &p_missing);
	void _finish_libraries(LibraryBuild *p_build);
	void _collect_libraries(bool p_wait);
	Color _stone_custom(const TerrainGenerator3D *p_gen, const Stone &p_stone, const Vector3 &p_axes, RandomPCG &r_rng) const;
	GroupInstance _add_instance(const Ref<MultiMesh> &p_multimesh, const Ref<Material> &p_material, real_t p_visibility, real_t p_margin) const;
	static void _set_lod_scale(GroupInstance &r_group, real_t p_scale);
	GroupInstance _add_group_instance(const Ref<MultiMesh> &p_multimesh, uint32_t p_library, real_t p_visibility, real_t p_margin, bool p_detail = false);
	static void _free_instances(LocalVector<GroupInstance> &r_instances);
	template <typename F>
	void _for_drawn(F p_function) const;
	RID _scenario() const;
	real_t min_size = 0.08; // m, b axis: smaller grains stay in the ground material
	real_t river_min_area = 2.0e5;
	int max_stones_per_cell = 20000;
	bool collision_enabled = true;
	real_t collision_min_size = 0.35; // m, b axis
	real_t collision_radius = 80.0;
	uint32_t collision_layer = 1;
	real_t build_budget_msec = 4.0;
	bool close_up_enabled = true;
	real_t close_up_radius = 8.0; // m from the target to a stone's surface
	int close_up_max_shapes = 12;
	bool streaming = true;
	// Editor preview (docs/ideas/editor-tools.md, A): in the scene being edited, stones stream round the editor's view.
	bool editor_preview = true;
	WorldExclusions exclusions; // keep-out areas for stones (WorldExclusion3D), read on the main thread
	void _on_exclusions_changed(const Rect2 &p_area);

	ObjectID generator_id;
	LocalVector<River> rivers;
	bool rivers_ready = false;
	bool ledge_slabs = true; // the caprock slabs along the benches' lips (TerrainGenerator3D.get_ledge_lips)
	Mutex rivers_lock; // _prepare_rivers: workers may ask for the list at once
	HashMap<uint32_t, Library> libraries;
	HashMap<int, Ref<ShaderMaterial>> materials; // per rock type, with this field's lichen and moss
	HashMap<Vector3i, Cell> cells; // (layer, cell x, cell z)
	LocalVector<Rect2> hole_rects; // holes opened while placing (cave mouths), whose built cells are built again
	ObjectID holes_watched; // the generator whose holes_changed rebuilds cells (holes others open: caves)
	int building = 0;
	void _watch_holes();
	void _on_holes_changed(const Rect2 &p_rect);
	ObjectID stand_watched; // the WorldStand whose stand_changed rebuilds the detail cells (trails, rooting)
	ObjectID ground_watched; // the WorldGround whose relief_changed rebuilds the detail cells (bank and cliff relief)
	void _watch_stand();
	void _on_stand_changed(const Rect2 &p_rect);
	Rect2 stand_dirty; // changes gathered over a frame, rebuilt once (_apply_stand_changes)
	bool stand_queued = false;
	void _apply_stand_changes();
	Rect2 relief_dirty; // WorldGround.relief_changed areas gathered over a frame (rebuilt with the stand's)
	void _watch_ground();
	void _on_relief_changed(const Rect2 &p_rect);
	Vector3 last_target;
	bool have_target = false;
	double last_build_msec = 0.0;
	double last_detail_msec = 0.0; // the main thread's share of the ground detail in the last streaming update
	double last_library_msec = 0.0;
	int stone_count = 0;
	HashMap<uint64_t, MultiMeshInstance3D *> close_instances; // (library << 16 | variant)
	Vector3 close_target;
	bool close_dirty = true;
	// Breaking (break_stone): each shape's fracture into rough pieces, built on a worker as stones come near (or at
	// the first hit), as a PhysXBlastAsset; the broken stones by position, so they stay broken when cells rebuild.
	struct Fracture {
		Ref<Resource> asset;
		float volume = 0.0f; // the shape's volume in its own units
		uint8_t state = 0; // 0 none, 1 building, 2 ready, 3 failed
		void *job = nullptr;
		WorkerThreadPool::TaskID task = 0;
	};
	HashMap<uint64_t, Fracture> fractures; // (library << 16 | variant)
	HashSet<Vector3i> broken_stones; // cm
	LocalVector<ObjectID> breakables;
	int break_pieces = 10;
	real_t break_prepare_radius = 6.0;
	real_t break_density = 0.0; // kg/m3; 0: each rock type's measured density (RockGenerator::get_density)
	void _start_fracture(uint64_t p_key);
	bool _finish_fracture(uint64_t p_key, bool p_wait);
	void _update_breakable();
	Node3D *_spawn_breakable(Group &p_grp, int p_k, uint64_t p_key, bool p_fall);

	// Live rockfall: cliff blocks come loose by a Poisson process whose rate follows the weather (frost, thaw, rain).
	struct PendingFall {
		Vector3 origin; // the block, found again by its position when its fracture is ready
		uint64_t key = 0;
	};
	bool live_rockfall = true;
	// The ground side of the contact (docs/ideas/rocks.md, "Stone and ground contact"): a global mask around the
	// target the terrain material reads, R the damp ring round each stone's foot, G fines banked on its uphill side.
	bool ground_contact = true;
	bool wind_obstacles = true;
	Ref<ImageTexture> contact_texture;
	Vector2 contact_origin = Vector2(1e30, 1e30);
	bool contact_dirty = true;
	uint64_t contact_usec = 0;
	// The stamping runs on a worker (main thread: deciding, the obstacle list and the upload).
	struct ContactJob {
		Vector2 origin;
		const TerrainGenerator3D *gen = nullptr;
		PackedVector4Array stones; // as get_obstacles() gives them
		Vector<uint8_t> data;
		uint64_t start = 0;
		uint64_t end = 0;
	};
	ContactJob *contact_job = nullptr;
	WorkerThreadPool::TaskID contact_task = WorkerThreadPool::INVALID_TASK_ID;
	static void _contact_job(void *p_job);
	void _finish_contact(bool p_wait);
	void _sync_scree_blocks() const;
	void _update_contact(bool p_force);
	void _clear_contact();
	// The frost-sorted ground for the terrain material: terrain_frost_map (RGBA8: r gate, g stone share, b the fines' dome) over
	// terrain_frost_rect, a FROST_MAP_SIZE square round the target.
	static constexpr int FROST_MAP_RES = 512;
	static constexpr real_t FROST_MAP_SIZE = 64.0;
	struct FrostMapJob {
		const RockField3D *field = nullptr;
		const TerrainGenerator3D *gen = nullptr;
		FrostClimate fc;
		Vector2 origin;
		Vector<uint8_t> data;
		bool any = false;
	};
	FrostMapJob *frost_map_job = nullptr;
	WorkerThreadPool::TaskID frost_map_task = WorkerThreadPool::INVALID_TASK_ID;
	Ref<ImageTexture> frost_map_texture;
	Vector2 frost_map_origin = Vector2(1e30, 1e30);
	bool frost_map_published = false;
	static void _frost_map_job(void *p_job);
	void _update_frost_map();
	void _finish_frost_map(bool p_wait);
	void _clear_frost_map();
	real_t rockfall_rate = 4.0; // falls per game hour in rockfall_radius
	real_t rockfall_radius = 150.0;
	int rockfall_max = 16;
	LocalVector<PendingFall> pending_falls;
	LocalVector<ObjectID> falls;
	// A loosed block's socket (docs/ideas/rocks.md, "Falls that start in the hill"): while some of it is still in the
	// hill the block collides only with this, the ground round it with the block's own seat cut into it, so it leaves
	// from where it lay; each piece goes back to the world's collision once none of it is under the ground.
	struct Socket {
		ObjectID node;
		RID body;
		RID shape;
		uint32_t mask = 1;
		double age = 0.0;
	};
	LocalVector<Socket> sockets;
	bool _socket_build(const Transform3D &p_seat, const Ref<ArrayMesh> &p_mesh, const Array &p_hulls, real_t p_reach, Socket &r_socket);
	void _update_sockets(double p_delta);
	void _free_socket(Socket &r_socket);
	bool _under_ground(const Vector3 &p_point) const;
	double thaw_left = 0.0; // game seconds of thaw left
	real_t last_air = 1e9;
	RandomPCG fall_rng;
	real_t _rockfall_air(const Vector3 &p_pos) const;
	bool _find_stone(const Vector3 &p_origin, Cell *&r_cell, int &r_group, int &r_k);
	bool _pick_fall(const Vector3 &p_center, real_t p_min, real_t p_max, Vector3 &r_origin, uint64_t &r_key, bool p_ledges = false);
	void _update_rockfall(double p_delta);
	void _update_process();

	struct CloseJob {
		uint32_t library = 0;
		int variant = 0;
		WorkerThreadPool::TaskID task = WorkerThreadPool::INVALID_TASK_ID;
		void *job = nullptr;
	};
	LocalVector<CloseJob> close_jobs;

	// Moss as geometry on the close-up stones (rock_moss.h): one shell per stone, built on a worker.
	bool moss_cushions = true;
	struct MossShell {
		Node3D *node = nullptr;
		RockMoss::Job *job = nullptr;
		WorkerThreadPool::TaskID task = WorkerThreadPool::INVALID_TASK_ID;
		bool wanted = true;
		int triangles = 0;
	};
	HashMap<Vector3i, MossShell> moss_shells; // by the stone's origin in cm
	HashMap<uint64_t, RockMoss::Source> moss_sources; // the close-up shapes' surfaces (library << 16 | slot)
	void _update_moss(const HashMap<uint64_t, LocalVector<Transform3D>> &p_near_xf, const HashMap<uint64_t, LocalVector<Color>> &p_near_cd, bool p_wait);
	void _finish_moss(bool p_wait);
	void _clear_moss();

	TerrainGenerator3D *_get_generator() const;
	Vector3 _target_position() const;
	real_t _cell_size(Layer p_layer) const;
	int _variant_count(uint32_t p_key) const;
	uint32_t _library_key(RockGenerator::RockType p_type, RockGenerator::Family p_family, int p_bin) const;
	Library *_ensure_library(uint32_t p_key);
	void _ensure_libraries(const LocalVector<uint32_t> &p_keys);
	void _prepare_rivers();
	// Ground detail on river beds (docs/ideas/ground-detail.md, "River and stream beds"): the river layer's segments
	// near a rectangle, each with its bed's median size, and the bed one gives at a point (its pools and riffles).
	void _river_segments(const Rect2 &p_rect, LocalVector<RiverSeg> &r_segs) const;
	static bool _river_bed(const RiverSeg &p_seg, const Vector2 &p_xz, RiverBed &r_bed, float p_texel = 0.0f);
	RockGenerator::RockType _type_at(const TerrainGenerator3D *p_gen, const Vector3 &p_pos) const;

public:
	RockGenerator::RockType get_rock_type_at(const Vector3 &p_position) const { return _type_at(_get_generator(), p_position); }

	// Rockfall dust (docs/ideas/rocks.md, "Rockfall dust with PhysX Flow"): fines thrown up where falling pieces hit
	// (kinetic energy lost times rockfall_dust_per_joule), shed by new fracture faces, and abraded by pieces sliding
	// or rolling on the ground. PhysXRockDust3D takes them into Flow.
	struct Dust {
		Vector3 position; // the piece's underside
		Vector3 velocity; // the piece's motion before the hit (m/s)
		float mass = 0.0f; // kg of fines
		float radius = 0.3f; // the piece's size (m)
	};

private:
	bool rockfall_dust = true;
	// Stones that react (docs/ideas/ground-detail.md, "Stones that react"): under a world_contact body (feet, wheels,
	// anything in the group) the small stones it touches become rigid bodies for a moment (an active zone of
	// particles round the contact, as Servin et al.'s multiscale terrain), drawn by their own instance as they move,
	// and go back to records once at rest; the finest are shoved out of the footprint without bodies.
	bool stones_react = true;
	int react_max_bodies = 32;
	struct Loose {
		RID body, shape;
		Vector3i cell;
		uint32_t group = 0, k = 0;
		float scale = 1.0f, reach = 0.0f, idle = 0.0f, age = 0.0f;
	};
	LocalVector<Loose> loose;
	HashMap<ObjectID, Vector3> react_last; // contact bodies' last centres (their speed when they are not physics bodies)
	WorldWalkerSteps react_walkers; // characters' footfalls (they press their soles, not their body shapes)
	struct ReactPress { // what one contact presses this frame
		Vector3 center, vel;
		float bottom = 0.0f, foot = 0.0f, hu = 0.0f, hw = 0.0f;
		Vector2 fu, fv;
		bool oval = false, wheel = false;
	};
	uint64_t react_promoted = 0, react_shoved = 0, react_pressed = 0, react_settled = 0;
	void _update_react(double p_delta);
	void _free_loose(uint32_t p_index);
	void _clear_react();
	real_t dust_per_joule = 2e-5; // kg of airborne fines per joule an impact takes out of a piece
	struct PieceTrack {
		Vector3 velocity;
		uint64_t tick = 0;
		int seen = 0;
	};
	struct DustTrack {
		HashMap<uint32_t, PieceTrack> pieces; // by chunk
		int ticks = 0;
	};
	HashMap<uint64_t, DustTrack> dust_tracks; // by the breakable's ObjectID
	LocalVector<Dust> dust_events;
	struct SnowDust {
		Vector3 at; // mass-weighted sum of positions
		float mass = 0.0f; // kg
		float radius = 0.0f;
	};
	HashMap<Vector2i, SnowDust> snow_dust; // fines settling near their hit, to the snow contract once a second
	float snow_dust_timer = 0.0f;
	real_t dust_total = 0.0; // kg, since the field entered the tree
	int dust_impacts = 0;
	uint64_t dust_tick = 0;
	ObjectID dust_node;
	void _update_dust(double p_delta);
	void _add_dust(const Vector3 &p_position, const Vector3 &p_velocity, float p_mass, float p_radius);
	void _update_dust_node();

private:
	// p_libs and p_seeds: the ground detail's snapshot (DetailJob) when placing off the main thread.
	void _place_ledges(const TerrainGenerator3D *p_gen, Layer p_layer, const Rect2 &p_rect, uint32_t p_seed, LocalVector<Stone> &r_stones);
	void _place(Layer p_layer, const Rect2 &p_rect, uint32_t p_seed, LocalVector<Stone> &r_stones, const HashMap<uint32_t, Library *> *p_libs = nullptr, const LocalVector<DetailSeed> *p_seeds = nullptr);
	void _rest(const TerrainGenerator3D *p_gen, Stone &r_stone, const Library &p_lib, const Vector3 &p_xz, real_t p_yaw, real_t p_sink, const Vector3 &p_tilt_axis, real_t p_tilt, real_t p_follow_ground) const;
	Ref<ShaderMaterial> _material(RockGenerator::RockType p_type, RockGenerator::Family p_family = RockGenerator::FAMILY_ROCKFALL, bool p_detail = false, bool p_old = false);
	Ref<ShaderMaterial> _material_for(uint32_t p_library, bool p_detail = false); // by library key (RF_OLD_BIN: an old surface)
	void _build_cell(const Vector3i &p_key);
	void _free_cell(Cell &r_cell);
	void _update_thinning(const Vector3 &p_target);
	static Transform3D _drawn_xform(const Group &p_group, uint32_t p_k) {
		const real_t s = p_k >= uint32_t(p_group.keep_min) ? p_group.widen : 1.0f;
		return s == 1.0f ? p_group.xforms[p_k] : Transform3D(p_group.xforms[p_k].basis.scaled(Vector3(s, s, s)), p_group.xforms[p_k].origin);
	}
	void _upload_widened(Group &r_group);
	static const int FAR_BLOCK = 8;
	struct FarBlock {
		LocalVector<GroupInstance> instances;
		uint64_t sig = 0; // the cells it holds
	};
	struct FarJob {
		RockField3D *field = nullptr;
		Vector3i key; // (layer, block x, block z)
		uint64_t sig = 0;
		LocalVector<Vector3i> cells;
		TerrainGenerator3D *gen = nullptr;
		HashMap<uint64_t, Vector<float>> records; // (library << 16 | variant) -> MultiMesh records
		LocalVector<uint32_t> missing;
		LocalVector<Transform3D> holes; // (as CoarseJob.holes)
		WorkerThreadPool::TaskID task = WorkerThreadPool::INVALID_TASK_ID;
	};
	HashMap<Vector3i, FarBlock> far_blocks;
	HashMap<Vector3i, FarJob *> far_jobs;
	Vector3 far_last_target = Vector3(1e20, 0, 1e20);
	int far_last_views = -1;
	int far_last_cells = -1;
	bool far_fill = false;
	bool _far_layer(int p_layer) const;
	bool _far_on() const { return far_radius > 0.0; }
	void _far_place(FarJob &r_job);
	static void _far_job(void *p_job);
	void _far_commit(FarJob &r_job);
	void _free_far(FarBlock &r_block);
	void _far_cancel();
	void _update_far(const Vector3 &p_target, bool p_all);
	// The far cover map (rock_far_cover_map): the stones' plan cover and colour to 4 km at 32 m texels, which the
	// terrain material blends in where the stones themselves are no longer drawn.
	static const int FAR_COVER_RES = 256;
	static constexpr real_t FAR_COVER_TEXEL = 32.0;
	Ref<ImageTexture> far_cover_texture;
	// Where each texel's tone takes over from its drawn stones (rock_far_reach_map, RG8: the fade's start and end
	// distance from the camera, FAR_REACH_UNIT m a step): the river beds' own reach, the rest the far tier's 250 to
	// 700 m. Texels without stones take their neighbours' (so the filtered map does not blend a narrow bed's reach away).
	static constexpr real_t FAR_REACH_UNIT = 8.0;
	Ref<ImageTexture> far_reach_texture;
	Vector2 far_cover_origin = Vector2(1e20, 1e20);
	void _update_far_cover(const Vector3 &p_target, bool p_force);
	// The viewers the cells and the far tier stream round (StreamingSource3D, SYSTEM_ROCKS, plus the default viewer),
	// read once per streaming update; the ground detail stays round the camera (_detail_center).
	StreamingViews stream_views[LAYER_MAX];
	StreamingViews far_views;
	const Node3D *_default_viewer() const;
	void _read_views();
	void _update_streaming(bool p_all);
	void _update_close_up(bool p_wait);
	void _clear_close_up();

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	void set_generator(const NodePath &p_path);
	NodePath get_generator() const { return generator_path; }
	void set_follow_target(const NodePath &p_path) { follow_target_path = p_path; }
	NodePath get_follow_target() const { return follow_target_path; }
	void set_terrain3d(const NodePath &p_path) { terrain3d_path = p_path; }
	NodePath get_terrain3d() const { return terrain3d_path; }
	int write_terrain3d_holes();
	void set_seed(int p_seed);
	int get_seed() const { return seed; }
	void set_rock_type(RockGenerator::RockType p_type);
	RockGenerator::RockType get_rock_type() const { return rock_type; }
	void set_soft_rock_type(RockGenerator::RockType p_type);
	RockGenerator::RockType get_soft_rock_type() const { return soft_rock_type; }
	void set_erratic_rock_type(RockGenerator::RockType p_type);
	RockGenerator::RockType get_erratic_rock_type() const { return erratic_rock_type; }
	void set_use_strata(bool p_use);
	bool get_use_strata() const { return use_strata; }
	void set_variants(int p_variants);
	int get_variants() const { return variants; }
	void set_detail(real_t p_detail);
	real_t get_detail() const { return detail; }
	void set_lichen_cover(real_t p_cover);
	real_t get_lichen_cover() const { return lichen_cover; }
	void set_moss_cover(real_t p_cover);
	real_t get_moss_cover() const { return moss_cover; }
	void set_mineral_glints(bool p_enabled);
	bool is_mineral_glints() const { return mineral_glints; }
	void set_coast_collision(bool p_enabled);
	bool is_coast_collision() const { return coast_collision; }
	void set_cave_mouths(bool p_enabled);
	bool is_cave_mouths() const { return cave_mouths; }
	void set_ground_blend(bool p_enabled);
	void set_ground_contact(bool p_enabled);
	void set_ground_detail(bool p_enabled);
	bool is_ground_detail() const { return ground_detail; }
	void set_ground_detail_pixels(real_t p_pixels);
	real_t get_ground_detail_pixels() const { return ground_detail_pixels; }
	void set_ground_detail_reference_height(int p_height);
	int get_ground_detail_reference_height() const { return ground_detail_reference_height; }
	void set_ground_detail_max_radius(real_t p_radius);
	real_t get_ground_detail_max_radius() const { return ground_detail_max_radius; }
	void set_ground_detail_max_per_cell(int p_count) { ground_detail_max_per_cell = MAX(p_count, 1); }
	void set_ground_detail_tail(bool p_enabled);
	bool is_ground_detail_tail() const { return ground_detail_tail; }
	int get_ground_detail_max_per_cell() const { return ground_detail_max_per_cell; }
	// Stones the detail layers hold now, and the instance count per layer (for benches).
	int get_ground_detail_count(int p_layer = -1) const;
	void set_moss_cushions(bool p_enabled);
	bool is_moss_cushions_enabled() const { return moss_cushions; }
	int get_moss_shell_count() const;
	int get_moss_triangle_count() const;
	int get_moss_pending() const;
	bool is_ground_contact_enabled() const { return ground_contact; }
	// The contact map's side (m) and resolution (texels a side).
	static constexpr real_t CONTACT_SIZE = 64.0;
	static constexpr int CONTACT_RES = 1024;
	uint64_t get_last_contact_usec() const { return contact_usec; }
	Ref<ImageTexture> get_contact_texture() const { return contact_texture; }
	bool is_ground_blend() const { return ground_blend; }
	void set_ground_blend_height(real_t p_height);
	real_t get_ground_blend_height() const { return ground_blend_height; }
	void set_ground_material(const Ref<ShaderMaterial> &p_material);
	int load_scan_set(const String &p_dir);
	void set_cliff_block_max_slope(real_t p_degrees) {
		cliff_block_max_slope = p_degrees;
		_kit_reset(true);
		rebuild();
	}
	real_t get_cliff_block_max_slope() const { return cliff_block_max_slope; }
	void set_desert_varnish(bool p_enabled) {
		desert_varnish = p_enabled;
		_update_varnish(true);
	}
	bool is_desert_varnish() const { return desert_varnish; }
	float get_varnish_amount() const { return varnish_amount; }
	void set_karst(bool p_enabled) {
		if (karst == p_enabled) {
			return;
		}
		karst = p_enabled;
		_karst_reset(true);
	}
	bool is_karst() const { return karst; }
	void contract_swallets(const Rect2 &p_rect, LocalVector<WorldSwallet> &r_out) const override;
	void contract_resurgences(const Rect2 &p_rect, LocalVector<WorldResurgence> &r_out) const override;
	void set_block_fields(bool p_enabled) {
		if (block_fields == p_enabled) {
			return;
		}
		block_fields = p_enabled;
		rebuild();
	}
	bool is_block_fields() const { return block_fields; }
	// The block field at a point: x the gate (0..1), y the block streams' stripe share there (1 on a stripe).
	Vector2 get_block_field_at(const Vector3 &p_position) const;
	Dictionary get_block_factors(const Vector3 &p_position) const; // for benches: each factor of the block field gate
	struct BlockClimate {
		bool on = false;
		float maat = 99.0f, warm = 99.0f; // mean annual and warmest month air at the reference height, C
		float lapse = 5.5f, lapse_warm = 5.5f; // K/km
		float reference = 0.0f;
		float wet = 0.0f; // the frost sorting's water (_frost_climate's wet): where deep fine soil sorts instead
	};
	static void _block_climate(BlockClimate &r_climate);
	float _block_gate(const TerrainGenerator3D *p_gen, const BlockClimate &p_climate, const Vector3 &p_at, float &r_slope_deg, Vector3 &r_fall, Dictionary *r_factors = nullptr) const;
	void set_cliff_kit(bool p_enabled) {
		cliff_kit = p_enabled;
		_kit_reset(true);
		rebuild();
	}
	bool is_cliff_kit() const { return cliff_kit; }
	void set_cliff_recess(bool p_enabled) {
		cliff_recess = p_enabled;
		_kit_reset(true);
		rebuild();
	}
	bool is_cliff_recess() const { return cliff_recess; }
	String get_scan_dir() const { return scan_dir; }
	Ref<ShaderMaterial> get_ground_material() const { return ground_material; }
	void set_layer_enabled(int p_layer, bool p_enabled);
	bool is_layer_enabled(int p_layer) const;
	void set_layer_density(int p_layer, real_t p_density);
	real_t get_layer_density(int p_layer) const;
	void set_far_thinning(bool p_enabled) { far_thinning = p_enabled; }
	void set_lod_clusters(bool p_enabled);
	void set_ledge_slabs(bool p_enabled);
	bool is_ledge_slabs() const { return ledge_slabs; }
	void set_rt_instanced_cells(bool p_enabled);
	bool is_rt_instanced_cells() const { return rt_instanced_cells; }
	Dictionary get_rt_stats() const;
	// The cliff kit's squares: built, loaded from the world cache, the build time, and those held with their boxes.
	Dictionary get_kit_stats() const;
	TypedArray<Dictionary> get_drawn_groups() const;
	Array get_meshes() const;
#ifndef NAVIGATION_3D_DISABLED
	static void navmesh_parse_init();
	static void navmesh_parse_source_geometry(const Ref<NavigationMesh> &p_navigation_mesh, Ref<NavigationMeshSourceGeometryData3D> p_source_geometry_data, Node *p_node);
#endif
	void set_far_widen(bool p_enabled) { far_widen = p_enabled; }
	Ref<Texture2D> get_far_cover_texture() const { return far_cover_texture; }
	bool is_far_widen() const { return far_widen; }
	void set_far_radius(real_t p_radius);
	real_t get_far_radius() const { return far_radius; }
	void set_far_min_size(real_t p_size);
	real_t get_far_min_size() const { return far_min_size; }
	int get_far_stone_count() const;
	void build_far(); // places the far tier now (stills: streaming off)
	bool is_far_thinning() const { return far_thinning; }
	bool is_lod_clusters() const { return lod_clusters; }
	void set_layer_radius(int p_layer, real_t p_radius);
	real_t get_layer_radius(int p_layer) const;
	void set_min_size(real_t p_size);
	real_t get_min_size() const { return min_size; }
	void set_river_min_area(real_t p_area);
	real_t get_river_min_area() const { return river_min_area; }
	void set_max_stones_per_cell(int p_count) { max_stones_per_cell = MAX(p_count, 1); }
	int get_max_stones_per_cell() const { return max_stones_per_cell; }
	void set_collision_enabled(bool p_enabled);
	bool is_collision_enabled() const { return collision_enabled; }
	void set_collision_min_size(real_t p_size) { collision_min_size = MAX(p_size, real_t(0.0)); }
	real_t get_collision_min_size() const { return collision_min_size; }
	void set_collision_radius(real_t p_radius) { collision_radius = MAX(p_radius, real_t(0.0)); }
	real_t get_collision_radius() const { return collision_radius; }
	void set_collision_layer(uint32_t p_layer) { collision_layer = p_layer; }
	uint32_t get_collision_layer() const { return collision_layer; }
	void set_build_budget_msec(real_t p_msec) { build_budget_msec = MAX(p_msec, real_t(0.1)); }
	real_t get_build_budget_msec() const { return build_budget_msec; }
	void set_cell_threads(bool p_enabled);
	bool is_cell_threads() const { return cell_threads; }
	void set_ground_detail_rivers(bool p_enabled);
	void set_stones_react(bool p_enabled);
	bool is_stones_react() const { return stones_react; }
	void set_react_max_bodies(int p_count) { react_max_bodies = MAX(p_count, 0); }
	int get_react_max_bodies() const { return react_max_bodies; }
	int get_loose_count() const { return int(loose.size()); }
	Dictionary get_react_stats() const;
	bool is_ground_detail_rivers() const { return detail_rivers; }
	void set_frost_sorting(bool p_enabled);
	void set_frost_rubble(bool p_enabled);
	void set_runoff_gravel(bool p_enabled);
	bool is_runoff_gravel() const { return runoff_gravel; }
	void set_snow_burial(bool p_enabled);
	bool is_snow_burial() const { return snow_burial; }
	void set_rain_pedestals(bool p_enabled);
	bool is_rain_pedestals() const { return rain_pedestals; }
	// (bare soil's stone share 0..1, soil lost round the stones m) at a point: where the rain leaves pedestals.
	Vector2 get_pedestal_at(const Vector3 &p_position) const;
	PackedVector4Array get_pedestal_spots(const Rect2 &p_rect, real_t p_step = 2.0, int p_max_count = 64) const;
	bool is_frost_sorting() const { return frost_sorting; }
	bool is_frost_rubble() const { return frost_rubble; }
	// How strongly the ground sorts at a point (0..1), and its stone share there (x: gate, y: share), for benches.
	Dictionary get_frost_factors(const Vector3 &p_position) const;
	Vector2 get_frost_at(const Vector3 &p_position) const;
	float get_frost_rubble_at(const Vector3 &p_position) const;
	void set_ground_wear(bool p_enabled);
	bool is_ground_wear() const { return ground_wear; }
	void set_ground_detail_tiles(bool p_enabled);
	bool is_ground_detail_tiles() const { return ground_detail_tiles; }
	Dictionary get_ground_detail_tile_stats() const;
	void set_ground_detail_cover(bool p_enabled);
	bool is_ground_detail_cover() const { return ground_cover; }
	Ref<Texture2D> get_ground_detail_cover_texture(int p_level) const;
	Rect2 get_ground_detail_cover_rect(int p_level) const; // the map's world xz rect (empty before it is built)
	void set_ground_detail_threads(bool p_enabled);
	bool is_ground_detail_threads() const { return detail_threads; }
	int get_ground_detail_pending() const { return int(detail_jobs.size()); }
	// Cells of the coarse layers still to come round the views: wanted and not down yet (those on workers among them),
	// and the shape libraries they wait on. Before the first streaming pass (no terrain result yet, or not in the tree)
	// it is 1 while streaming: a still waiting on it must not be taken before the cells are even asked for.
	int get_cells_pending() const { return (streaming && stream_coarse_wanted < 0) ? 1 : int(MAX(int64_t(stream_coarse_wanted), int64_t(coarse_jobs.size())) + library_builds.size()); }
	double get_last_detail_msec() const { return last_detail_msec; }
	void set_close_up_enabled(bool p_enabled);
	bool is_close_up_enabled() const { return close_up_enabled; }
	void set_close_up_radius(real_t p_radius) { close_up_radius = MAX(p_radius, real_t(0.0)); close_dirty = true; }
	real_t get_close_up_radius() const { return close_up_radius; }
	void set_close_up_max_shapes(int p_count) { close_up_max_shapes = MAX(p_count, 1); }
	int get_close_up_max_shapes() const { return close_up_max_shapes; }
	int get_close_up_shape_count() const;
	int get_close_up_triangle_count() const;
	void set_editor_preview(bool p_enable);
	bool is_editor_preview() const { return editor_preview; }
	Callable get_rebuild_button();
	void set_streaming(bool p_streaming);
	bool is_streaming() const { return streaming; }

	// Breaking stones (PhysX Blast; needs the godot_physx module). break_stone swaps the stone nearest p_position
	// (within its reach) for a PhysXDestructible3D of its pieces and applies p_damage there; returns that node.
	void set_break_pieces(int p_pieces) { break_pieces = CLAMP(p_pieces, 2, 48); fractures.clear(); }
	int get_break_pieces() const { return break_pieces; }
	void set_break_prepare_radius(real_t p_radius) { break_prepare_radius = MAX(p_radius, real_t(0.0)); }
	real_t get_break_prepare_radius() const { return break_prepare_radius; }
	void set_break_density(real_t p_density) { break_density = MAX(p_density, real_t(0.0)); }
	real_t get_break_density() const { return break_density; }
	Node *break_stone(const Vector3 &p_position, real_t p_damage = 10.0, real_t p_radius = 1.0);
	void restore_broken();
	int get_broken_count() const { return broken_stones.size(); }
	bool is_breaking_supported() const;

	// Live rockfall (PhysX Blast): cliff blocks near the follow target fall now and then, more in frost, thaw and rain.
	void set_live_rockfall(bool p_enabled);
	bool is_live_rockfall() const { return live_rockfall; }
	void set_live_rockfall_rate(real_t p_rate) { rockfall_rate = MAX(p_rate, real_t(0.0)); }
	real_t get_live_rockfall_rate() const { return rockfall_rate; }
	void set_live_rockfall_radius(real_t p_radius) { rockfall_radius = MAX(p_radius, real_t(1.0)); }
	real_t get_live_rockfall_radius() const { return rockfall_radius; }
	void set_live_rockfall_max(int p_count) { rockfall_max = MAX(p_count, 1); }
	int get_live_rockfall_max() const { return rockfall_max; }
	real_t get_rockfall_trigger() const;
	// Rockfall dust: on by default; the field makes its own PhysXRockDust3D when the engine has Flow.
	void set_rockfall_dust(bool p_enabled);
	bool is_rockfall_dust() const { return rockfall_dust; }
	void set_rockfall_dust_per_joule(real_t p_v) { dust_per_joule = MAX(p_v, real_t(0.0)); }
	real_t get_rockfall_dust_per_joule() const { return dust_per_joule; }
	real_t get_rockfall_dust_total() const { return dust_total; }
	int get_rockfall_dust_impacts() const { return dust_impacts; }
	Node *get_rockfall_dust_node() const;
	// The dust thrown up since the last call (PhysXRockDust3D drains it every physics tick).
	void take_rockfall_dust(LocalVector<Dust> &r_events);
	Node *trigger_rockfall(const Vector3 &p_position, real_t p_radius = 30.0);

	// Drop every built cell and the river cache (after the generator ran again); streaming builds them anew.
	void rebuild();
	// Build every cell of every enabled layer that touches p_rect now, whatever the target (benches, stills).
	int build_area(const Rect2 &p_rect);
	int finish_streaming(double p_max_msec = 600000.0);
	void clear();
	// Where stones of at least p_min_size (b axis, m) meet the ground in p_rect, as VegetationField3D obstacles:
	// (x, ground y, z, footprint radius). Computed from the placement rules, built or not.
	PackedVector4Array get_obstacles(const Rect2 &p_rect, real_t p_min_size = 0.25);
	// True when get_obstacles() over p_rect answers at once; else its stones are being placed on workers: ask again.
	bool request_obstacles(const Rect2 &p_rect);
	int64_t get_obstacle_memory() const { return int64_t(obstacle_bytes); }
	int64_t get_obstacles_version() const { return obstacles_version; }
	// Boulders standing at least 0.5 m out of the ground, as world boxes for the weather's shelter (the
	// weather_shelter group): snow and sand drift in their lee.
	Array get_wind_obstacles(const Rect2 &p_rect);
	// WorldGround.coarse_cover_at: pebble, gravel and fine shares (0..1) from the cover maps, bilinear; the near map
	// where it reaches, else the far one; 0 outside both.
	Vector3 contract_cover_at(const Vector3 &p_position) const override;
	void contract_cover_points(const Vector2 *p_points, int p_count, Vector3 *r_cover) const override;
	// WorldGround.recess_at: where the cliff kit's pillars stand, how far the drawn face steps back to stand behind
	// them (x m along its horizontal outward normal) and the share (y). Thread-safe.
	Vector2 contract_recess_at(const Vector3 &p_position) const override;
	// WorldGround.frost_sorted_at: x the sorting's gate, y the stone share. Thread-safe.
	Vector2 contract_frost_sorted_at(const Vector3 &p_position) const override;
	bool contract_frost_map_shown() const override { return frost_map_published; }
	Vector4 contract_recess_vector_at(const Vector3 &p_position) const override;
	Vector2 _recess_query(const Vector3 &p_position, Vector3 *r_out) const;
	void contract_recess_points(const Vector3 *p_points, int p_count, Vector2 *r_recess) const override;
	bool contract_recess_ready() const override;
	const Object *contract_recess_object() const override { return this; }
	void contract_recess_state(void (*p_add)(void *p_user, const void *p_data, size_t p_size), void *p_user) const override;
	void contract_stones_near(const Rect2 &p_rect, LocalVector<float> &r_out) const override;
	static void _standing_append(const Stone &p_stone, const Library *p_lib, LocalVector<float> &r_out);
	Vector3 _cover_sample(const Vector2 &p_xz) const; // under cover_data_mutex
	Vector3 get_coarse_cover_at(const Vector3 &p_position) const { return contract_cover_at(p_position); }
	void set_wind_obstacles(bool p_enabled);
	bool is_wind_obstacles_enabled() const { return wind_obstacles; }
	// The stones of one layer in p_rect, each a Dictionary (position, basis, scale, footprint, film, rock_type,
	// family, variant): what the layer would place, for tests.
	static float shore_median_size(float p_tan_beta);
	Array get_stones(int p_layer, const Rect2 &p_rect);
	Array get_ledge_slabs(const Rect2 &p_rect);
	Array get_stone_caps(int p_layer, const Rect2 &p_rect, real_t p_tolerance = 0.03);
	int get_stone_count() const { return stone_count; }
	int get_cell_count() const { return cells.size(); }
	int get_cell_count_in(const Rect2 &p_rect, int p_layer = -1) const; // the built cells over a ground rect, of one layer or all (streaming checks)
	double get_last_build_msec() const { return last_build_msec; }
	double get_last_library_msec() const { return last_library_msec; }
	int get_library_triangle_count() const;
};

VARIANT_ENUM_CAST(RockField3D::Layer);
