/**************************************************************************/
/*  landscape_3d.h                                                        */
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

#include "terrain_breakline.h"
#include "terrain_virtual_texture.h"

#include "core/object/worker_thread_pool.h"
#include "core/os/rw_lock.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "core/variant/typed_array.h"
#include "modules/world/world_contracts.h"
#include "modules/world/world_exclusion_3d.h"
#include "scene/3d/node_3d.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/material.h"
#include "scene/resources/physics_material.h"
#include "servers/rendering/rendering_server_types.h"

#include <atomic>

class Camera3D;
class TerrainGenerator3D;

// A heightfield drawn as static chunk meshes with an LOD chain (docs/ideas/terrain.md, "Landscape3D: staged
// build"). Vertices never move in vertex(): an LOD switch swaps the chunk's mesh, so under path tracing each
// (chunk, level, edge mask) mesh gets one BLAS, built when first drawn and kept, and nothing is refit while the
// camera moves. Edges next to a coarser neighbour drop their odd vertices, so the ground is watertight with no
// skirts. Levels are picked by projected error with hysteresis, by distance to the chunk (not view direction),
// the same for raster and the tracer.
//
// Streaming ("Landscape3D: streaming and off-thread builds"): from a TerrainGenerator3D the grid is first read at
// every 4th point only; chunks the camera needs finer than that are read in full before the first frame, the rest
// on worker threads, nearest and most needed first. Meshes are built on worker threads and a new set of levels is
// shown only when all its meshes are ready, so a frame never mixes levels that do not fit.
class Landscape3D : public Node3D, public WorldReliefProvider, public WorldExclusionSource {
	GDCLASS(Landscape3D, Node3D);

public:
	// How an edit's heights combine with the ground (TerrainCarveBrush's modes, Unreal Landmass's blends).
	enum EditMode {
		EDIT_ADD, // the ground plus the value (m)
		EDIT_SET, // the value (the landscape's own y)
		EDIT_LOWER, // the lower of the ground and the value: dig down to a level
		EDIT_RAISE, // the higher: fill up to a level
	};
	static constexpr float UNREAD_ERROR = 1e30f; // a level's error while its points are not read

private:
	static constexpr int COARSE = 2; // level read first when streaming (every 4th point)
	static constexpr int STEEP_CELLS = 4; // a chunk's slope sub-cells a side (16 m at 64 quads of 1 m)
	// A chunk's sub-cells for the virtual texture: the steepest step's angle (255 = 90 degrees), which ways the
	// steep faces look (bits +x, -x, +z, -z: faces past 40 degrees), and each side's faces' height range (0 to 255
	// over the chunk's).
	struct SteepCells {
		uint8_t angle[STEEP_CELLS * STEEP_CELLS] = {};
		uint8_t face[STEEP_CELLS * STEEP_CELLS] = {};
		uint8_t lo[4][STEEP_CELLS * STEEP_CELLS] = {};
		uint8_t hi[4][STEEP_CELLS * STEEP_CELLS] = {};
	};

	// Which of the ground's two shaders a chunk, tile or batch is drawn with (_update_page_shader).
	struct PageShade {
		uint8_t on = 0; // 1 the page shader, without the blend per pixel; 2 the page shader for the pixels it serves
		uint64_t blend_until = 0; // some pixel needed the blend: the full shader until this frame
		uint64_t seen = 0; // the last report on its ground
		uint64_t since = 0; // reports have come without a long gap since
	};

	struct Chunk {
		RID instance;
		PageShade shade;
		float min_h = 0.0f;
		float max_h = 0.0f;
		SteepCells steep;
		float error[8] = {}; // largest height gap to level 0, per level, metres (an estimate while not fine)
		int lod = 0;
		int mask = 0;
		uint64_t mesh_key = UINT64_MAX;
		uint32_t gen = 0; // bumped when heights under the chunk's vertices or normals change
		float vt_change = 0.0f; // the most its heights moved since its mesh was last set (the virtual texture's rebakes)
		bool fine = true; // all heights read (false: only every 4th point, the rest interpolated)
		bool loading = false;
		RID body; // static heightfield near the collision target, at full detail
		RID shape;
		RID wall_shape; // its breaklines' ground and walls as a triangle mesh (the heightfield has holes there)
		RID wall_instance; // its breaklines' walls, drawn with their own materials
		bool shape_relief = false; // its collision carries the drawn relief (collision_relief, within collision_relief_radius)
		// Paged heights (fix 2): the chunk's (chunk_quads + 1)^2 heights when read in full, else empty (the 4 m grid
		// stands in). Errors and range from the 4 m grid, put back when the page is dropped.
		LocalVector<float> page;
		uint64_t page_used = 0;
		float coarse_error[8] = {};
		float coarse_min = 0.0f;
		float coarse_max = 0.0f;
	};
	struct MeshEntry {
		RID mesh;
		RID wall; // breakline walls (mask & MASK_LINES), else none
		uint64_t last_used = 0;
		int triangles = 0;
		int users = 0;
	};
	struct HeightJob {
		int chunk = 0;
		LocalVector<float> h; // (chunk_quads + 1)^2
		float min_h = 0.0f;
		float max_h = 0.0f;
		SteepCells steep;
		float error[8] = {};
	};
	struct MeshJob {
		uint64_t key = 0;
		int chunk = 0;
		int level = 0;
		int mask = 0;
		RenderingServerTypes::SurfaceData surface;
		LocalVector<RenderingServerTypes::SurfaceData> walls; // one per wall material
		LocalVector<RID> wall_materials;
		int triangles = 0;
		// How far TerrainMaterial3D's vertex() moves its vertices at most, metres. Under GroundSurface3D's patch the ground sinks by the skirt (the
		// patch covers whatever a deeper one sinks further), and terracettes stay within half a rise. _build_cliff_surface adds its relief.
		float reach = 1.0f + 0.5f * WorldContracts::TERRACETTE_RISE;
		int tile = -1; // a quadtree tile's index at depth (chunk unused), else -1
		int depth = 0;
		int k = 0; // a batch: the 2^k x 2^k pieces at depth - k under that tile, each with its edge mask in masks
		LocalVector<uint8_t> masks;
		bool built = false; // false: dropped by _cancel_meshes before it ran
	};
	// The quadtree above the chunks (docs/ideas/steep-ranges.md, "Large-world fix 1"; chunked LOD, Ulrich 2002): a
	// tile at depth d covers 2^d x 2^d chunks and is drawn as one mesh at level levels - 1 + d, with as many quads
	// as a chunk at its coarsest level. Far ground is a few big tiles instead of thousands of chunks.
	struct Tile {
		float min_h = 0.0f;
		float max_h = 0.0f;
		float geo = 0.0f; // largest gap between the tile's level and the reference grid points under it
		float cerr = 0.0f; // largest reference-level error of its chunks (the reference grid against every point)
		float cmax = 0.0f; // largest coarsest-level error of its chunks
		uint32_t gen = 0; // bumped with any of its chunks' gen
		float vt_change = 0.0f; // as Chunk::vt_change, over its chunks
		bool inside = false; // all its chunks are on the grid
		bool geo_ready = true; // geo measured (quick look: on workers once the 4 m grid under it is read in full)
	};
	struct TileDraw {
		RID instance;
		PageShade shade;
		uint64_t mesh_key = UINT64_MAX;
		int mask = 0;
		LocalVector<uint8_t> masks; // a batch's pieces' masks
	};

	// Run-time height edits (docs/ideas/landscape-runtime-edits.md): a sparse layer over the grid's valid points, in
	// tiles of EDIT_TILE x EDIT_TILE points, each holding the height offset (m) and the ground marks. Every height the
	// grid holds is the source's (or its interpolation) plus the layer's offset there: added wherever heights are
	// written (rebuild, pages, blocks, touch-ups), so the world cache keeps the source's heights. The layer is written
	// only on the main thread between worker batches (_apply_edits), under heights_lock.
	static constexpr int EDIT_TILE = 64;
	struct EditTile {
		float offset[EDIT_TILE * EDIT_TILE] = {};
		uint8_t disturbed[EDIT_TILE * EDIT_TILE] = {}; // turned soil (the stand map's g)
		uint8_t scorch[EDIT_TILE * EDIT_TILE] = {}; // fresh char (the stand map's b)
		Vector<uint8_t> cleared; // EDIT_TILE^2 kind bits (WorldExclusion3D::Kind), empty none: kept out of placers
	};
	HashMap<Vector2i, EditTile> edit_tiles;
	Rect2i edit_points; // the valid points any tile covers (empty: no edits)
	std::atomic<bool> has_edits{ false }; // edit_tiles not empty (read without the lock by contract readers' fast path)
	uint64_t edit_gen = 0; // bumped each time the layer changes
	uint64_t edit_state_hash = 0; // of the layer, for contract_relief_state (0: recompute)
	// The grid the layer's points were made on, to move it onto a new grid on rebuild (origin, spacing, vw, vh).
	Vector2 edit_origin;
	real_t edit_spacing = 0.0;
	struct EditRequest {
		Rect2 rect; // world x z
		Ref<Image> heights; // FORMAT_RF or RGF (g: the blend weight), null: marks only
		bool weighted = false;
		EditMode mode = EDIT_ADD;
		real_t weight = 1.0;
		Ref<Image> marks; // r disturbed, g scorch (0..1), null none
		uint32_t clear = 0;
		real_t clear_above = 0.05; // m the ground must move for clear to apply there (marks clear too)
	};
	LocalVector<EditRequest> edit_queue;
	int edit_wait_frames = 0;
	uint64_t edits_applied = 0;
	double last_edit_msec = 0.0;
	int last_edit_chunks = 0;
	Rect2 last_edit_rect;
	PackedByteArray edit_data_pending; // height_edits set before the grid exists
	uint64_t stand_edit_gen = UINT64_MAX;
	bool exclusion_registered = false;
	static inline LocalVector<Landscape3D *> edit_registry; // landscapes in a world (edits_for_source_at)
	static inline BinaryMutex edit_registry_mutex; // edits_for_source_at runs on worker threads (albedo, placers)
	std::atomic<uint64_t> edit_source{ 0 }; // the source node's id, set on the main thread at rebuild
	bool _edits_safe() const;
	void _apply_edits();
	void _apply_edit_request(const EditRequest &p_req, const Transform3D &p_xf, Rect2i &r_points, float &r_change);
	void _edits_changed(const Rect2i &p_points, float p_change);
	// Offsets to the grid's points (gx0 + i * step, gz0 + j * step), i < nx, j < nz, added to p_buf[j * p_stride + i];
	// points past the valid ones take the last valid row's and column's.
	void _add_edits(int p_gx0, int p_gz0, int p_step, int p_nx, int p_nz, float *p_buf, int p_stride) const;
	float _edit_point(int p_x, int p_z) const; // the offset at a grid point (clamped to the valid ones)
	float _edit_loose(int p_x, int p_z) const;
	float _edit_at_local(real_t p_fx, real_t p_fz) const; // bilinear, grid units
	Vector2 _marks_at_local(real_t p_fx, real_t p_fz) const; // (disturbed, scorch) 0..1, bilinear, grid units
	float _source_point(int p_x, int p_z, float p_offset) const; // the source's height at a grid point
	void _patch_point(int p_x, int p_z, float p_diff);
	void _remeasure_edited(int p_chunk);
	void _move_edits_to_grid();
	void _load_edit_data(const PackedByteArray &p_data);
	static bool _parse_edit_data(const PackedByteArray &p_data, HashMap<Vector2i, EditTile> &r_tiles, Vector2 &r_origin, real_t &r_spacing);
	void _edit_bounds();
	uint64_t _edit_hash();
	void _edit_tile_geo(const Rect2i &p_points, float p_change);

	NodePath source;
	// The ground of a saved scene draws itself (docs/ideas/editor-tools.md, A): rebuilt once its TerrainGenerator3D
	// source has a result and each time it generates again, in the editor and in the game; a TerrainMaterial3D as
	// material is pointed at that generator. Any other node with sample_heights(), or height_image, builds once as the
	// scene starts, and again at the node's own "generated" signal if it has one. A script's own rebuild() before the deferred one cancels it.
	bool auto_rebuild = true;
	bool rebuild_pending = false;
	void _cancel_meshes();
	void _refresh_area();
	void _queue_refresh(const Rect2 &p_area);
	ObjectID auto_source;
	void _auto_connect();
	void _auto_disconnect();
	void _on_source_generated();
	void _auto_rebuild();
	void _auto_first_build();
	static bool _can_sample(const Node *p_source);
	void _auto_material(Node *p_source);
	Ref<Image> height_image;
	Vector2 origin;
	real_t spacing = 1.0;
	int chunk_quads = 64;
	int lod_levels = 5;
	real_t lod_error = 1.0;
	real_t lod_error_now = 1.0; // lod_error at the quality level's scale (_read_lod_quality())
	real_t cliff_relief = 0.6; // m, rock ledges built into faces steeper than about 50 degrees at the finest level (0 = off)
	real_t terracette_relief = 1.0; // share of the grazing terracettes' steps drawn (WorldContracts::terracette_at; 0 = off)
	real_t bank_relief = 0.8; // m, slump scarps and lobes on banks of about 40 to 55 degrees at the finest level (0 = off)
	Ref<Material> material;
	// The ground material's runtime virtual texture (rendering/terrain/virtual_texture/*): one Landscape3D in the
	// scene owns it (the first that draws a TerrainMaterial3D).
	Ref<TerrainVirtualTexture> virtual_texture;
	uint64_t vt_heights_frame = 0;
	bool vt_heights_dirty = true; // a chunk's height range may have changed since the pages last read them
	Vector2 vt_heights_lift; // the node's height and the relief they were read with
	Vector2 vt_ranges_lift; // the same, for vt_ranges_stale
	bool vt_ranges_stale = true; // the same, for the ranges the pages keep of the heights under them
	Vector3 vt_grid_origin; // the grid's first point in world xz, and the node's y
	static void _vt_fine_range(void *p_self, const Rect2 &p_rect, float &r_lo, float &r_hi, float *r_side_lo, float *r_side_hi, uint8_t &r_face);
	Ref<Material> vt_material; // the material the pages were baked with
	void _vt_material_changed();
	static Landscape3D *vt_owner;
	void _update_virtual_texture(Camera3D *p_camera);
	void _update_page_shader(bool p_path_traced);
	RID page_drawn; // the colour pass material of ground on its pages (_update_page_shader)
	Vector3i page_reports; // the last readback's ground cells: served by a page, page not held, page cannot serve it
	int page_split_draws = 0; // drawn with both, each on its own pixels
	int page_shader_draws = 0; // chunks, tiles and batches drawn with the page shader (get_stats)
	void _clear_virtual_texture();
	bool cast_shadows = true;
	// The ground as an occluder for the camera pass's occlusion culling (docs/ideas/far-ring-occlusion-streaming.md,
	// step 1): a coarse lower envelope that never rises above the drawn ground (Battlefield's conservative terrain
	// triangles; Hill and Collin 2011), so the ring's ridges hide what lies behind them. Used only with
	// rendering/occlusion_culling/use_occlusion_culling on; the path tracer and the shadow passes are not culled by it.
	bool terrain_occluder = true;
	int occluder_cell_chunks = 2; // chunks a side per occluder cell
	RID occluder;
	RID occluder_instance;
	bool occluder_dirty = false;
	uint64_t occluder_built_usec = 0;
	int occluder_triangles = 0;
	bool occluder_unsupported = false; // the rendering server gave no occluder (no occlusion culling in the build)
	// Kept between builds (_update_occluder): each cell's lowest ground and hole flag, the mesh, and the chunks
	// changed since.
	LocalVector<float> occ_cells_min;
	LocalVector<uint8_t> occ_cells_open;
	PackedVector3Array occ_verts;
	PackedInt32Array occ_idx;
	LocalVector<int> occ_dirty_chunks;
	LocalVector<uint8_t> occ_chunk_marked;
	int occ_w = 0, occ_rc = -1, occ_k = 0;
	real_t occ_margin = -1.0;
	void _update_occluder(bool p_force);
	void _free_occluder();
	void _occ_mark(int p_chunk);
	NodePath camera_path;
	bool stream_heights = true;
	int quick_look = 1; // 0 off, 1 in the editor, 2 always: rough 4 m grid first on paged worlds, read in full behind
	bool collision_enabled = true;
	real_t collision_radius = 192.0;
	bool collision_relief = true; // the drawn relief (cliff, bank, terracettes) in the collision heights too
	real_t collision_relief_radius = 64.0; // m round the target where the collision tiles carry it
	NodePath collision_target;
	uint32_t collision_layer = 1;
	uint32_t collision_mask = 1;
	Ref<PhysicsMaterial> physics_material;
	int collision_tiles = 0;
	double last_collision_usec = 0.0;

	// The grid: gw x gh heights from origin, spacing apart (chunks x chunk_quads + 1 a side). Streamed from a
	// TerrainGenerator3D the grid is paged instead (docs/ideas/steep-ranges.md, "Large-world fix 2"): the 4 m grid
	// (every 4th point) whole, and full pages only for chunks read in full, at most height_pool_mb of them, the
	// least recently needed dropped first. heights is then empty.
	LocalVector<float> heights;
	bool paged = false;
	LocalVector<float> coarse; // cgw x cgh, every 4th grid point
	int cgw = 0;
	int cgh = 0;
	real_t height_pool_mb = 512.0;
	int pages = 0;
	LocalVector<real_t> last_scale; // per chunk, pixels per metre at the last pick (0 when skipped as far)
	uint64_t pages_dropped = 0;
	// Paged heights are whole steps of 1/256 m, and the 4 m grid and the pages are kept in the world cache on disk
	// (world_cache.h) under page_cache_base, a hash of the generator's inputs and result and the grid's placement, so
	// a later launch reads them instead of sampling the generator. Empty when the cache is off or cannot key it.
	String page_cache_base;
	std::atomic<uint64_t> pages_loaded{ 0 };
	std::atomic<uint64_t> pages_computed{ 0 };
	static constexpr int COARSE_BLOCK = 256; // 4 m points a side in one cached piece of the 4 m grid
	void _coarse_block_task(uint32_t p_block, void *p_userdata);
	// Quick look (paged worlds): rebuild() fills each block of the 4 m grid from every 8th point (bilinear between)
	// unless the world cache holds it, and the blocks are then read in full on workers, nearest the camera first, the
	// rough ones drawn meanwhile. block_exact: 1 read in full.
	static constexpr int ROUGH_STRIDE = 8;
	LocalVector<uint8_t> block_exact;
	int blocks_rough = 0;
	int block_wait_frames = 0; // _finish_blocks: frames a finished batch waited for the meshes
	std::atomic<int> blocks_done{ 0 }; // rebuild(): blocks its first read finished (its progress bar)
	struct BlockJob {
		int block = 0;
		bool done = false;
		LocalVector<float> h;
	};
	LocalVector<BlockJob> block_jobs;
	WorkerThreadPool::GroupID block_group = -1;
	std::atomic<bool> block_cancel{ false };
	float coarse_miss[8] = {}; // what the 4 m grid misses per level (rebuild's estimate), added to its errors
	// The quick look's estimate of coarse_miss runs on workers: sample chunks read in full against their 4 m points.
	struct MissJob {
		int chunk = 0;
		bool done = false;
		float full[8] = {};
		float coarse[8] = {};
	};
	LocalVector<MissJob> miss_jobs;
	LocalVector<int> miss_samples;
	bool miss_pending = false;
	WorkerThreadPool::GroupID miss_group = -1;
	void _miss_task(uint32_t p_index, void *p_userdata);
	void _launch_miss();
	void _finish_miss(bool p_wait);
	void _cancel_miss();
	void _apply_miss(const float *p_miss, bool p_tiles);
	void _aggregate_tiles();
	bool _read_page(int p_chunk, const TerrainGenerator3D *p_gen, LocalVector<float> &r_h);
	bool _read_block(int p_block, const TerrainGenerator3D *p_gen, LocalVector<float> &r_h, bool p_compute);
	void _rough_block_task(uint32_t p_block, void *p_userdata);
	void _block_task(uint32_t p_index, void *p_userdata);
	void _launch_blocks();
	void _finish_blocks(bool p_wait);
	void _cancel_blocks();
	void _coarse_errors(Chunk &r_chunk);
	String _page_name(int p_kind, int p_index) const;
	float _coarse_h(int p_x, int p_z) const;
	void _drop_pages();
	void _drop_page(int p_chunk);
	bool _has_heights() const { return !heights.is_empty() || !coarse.is_empty(); }
	// The grid's size and heights change together under heights_lock (write); the contracts other systems read from
	// their own threads (relief_at from plant and stone placement) hold it to read, so they never see one without the
	// other (a grid size ahead of its heights read past their end).
	mutable RWLock heights_lock;
	// Bumped (from one counter shared by every landscape, so no two grids share a value) whenever the heights or the
	// spacing change: _normal() keeps grid normals in a small per-thread memo tagged with it.
	std::atomic<uint64_t> height_gen{ 0 };
	void _bump_height_gen();
	int gw = 0;
	int gh = 0;
	int vw = 0; // valid points from the source; the grid repeats the last row and column past them
	int vh = 0;
	int cw = 0; // chunks along x
	int ch = 0; // chunks along z
	int levels = 1; // lod_levels clamped to the chunk size
	LocalVector<Chunk> chunks;
	HashMap<uint64_t, MeshEntry> meshes;
	// Holes from the source TerrainGenerator3D (cave mouths): per chunk holding any, one flag per quad
	// (chunk_quads^2, tested at its centre). Triangles whose centroid is in a hole quad are left out; such chunks keep the
	// finest level.
	HashMap<int, LocalVector<uint8_t>> chunk_holes;
	// Breaklines (docs/ideas/survey-terrain.md, item 3): the lines, cut into segments in the Landscape3D's own space at
	// rebuild(), and per chunk the segments within a grid step of it.
	TypedArray<TerrainBreakline> breaklines;
	int breakline_levels = 2;
	LocalVector<TerrainBreaklineMesh::Segment> bl_segs;
	LocalVector<RID> bl_line_materials; // per line: its material, else the default wall
	HashMap<int, LocalVector<int>> chunk_bl;
	Ref<Material> bl_default_material;
	// Mesh mask bits past the edge (1 to 8) and cliff (16, 32 << side) ones: the chunk cuts its triangles along its
	// breaklines and draws their walls; a side whose neighbour draws none (its level is past breakline_levels).
	static const int MASK_LINES = 512;
	static const int MASK_LINES_SIDE = 1024; // << side, 0 -z, 1 +x, 2 +z, 3 -x
	void _build_breaklines();
	void _stamp_breaklines(float *r_h, int p_stride, int p_x0, int p_z0, int p_w, int p_h) const;
	void _build_breakline_surface(MeshJob &r_job) const;
	void _breakline_triangles(int p_chunk, int p_level, int p_mask, const LocalVector<int> &p_idx, const Vector3 *p_verts, const Vector3 *p_norms, LocalVector<Vector3> &r_verts, LocalVector<Vector3> &r_norms, LocalVector<int> &r_idx, LocalVector<Vector3> *r_wall_verts, LocalVector<Vector3> *r_wall_norms, LocalVector<Vector2> *r_wall_uvs, LocalVector<int> *r_wall_lines) const;
	bool _breakline_height(real_t p_fx, real_t p_fz, real_t &r_h) const;
	void _sync_wall(int p_chunk);
	void _free_wall(Chunk &r_chunk);
	static void _add_mesh_entry(MeshEntry &r_entry, MeshJob &r_job);
	static void _declare_motion(RID p_mesh, const MeshJob &p_job);
	ObjectID hole_source;
	void _refresh_holes(const Rect2 &p_rect);
	void _on_holes_changed(const Rect2 &p_rect);
	bool _hole_tri(const LocalVector<uint8_t> *p_holes, int p_level, int p_a, int p_b, int p_c) const;
	LocalVector<int> indices[8][16]; // per (level, edge mask)
	// _measure()'s work per (level, lattice 1 or 4): each point a level's triangle covers, with its three corners and
	// their weights, worked out once in rebuild() exactly as _measure() would per chunk (the same floats).
	struct MeasureTap {
		uint16_t x = 0, z = 0;
		uint16_t vx[3] = {}, vz[3] = {};
		float w[3] = {};
	};
	LocalVector<MeasureTap> measure_taps[8][2];
	void _build_measure_taps(int p_level, int p_lattice);
	uint64_t frame = 0;
	Transform3D last_camera;
	Projection last_projection;
	real_t last_viewport_height = 0.0;
	bool lods_dirty = true;
	bool have_camera = false;

	// The stand's ground map (WorldStand worn trails and boar rooting) for TerrainMaterial3D: globals
	// terrain_stand_map (RGBA8: r trail wear, g fresh rooting, b burn scars, a soil turned by edits) and terrain_stand_rect, a STAND_SIZE
	// square round the camera.
	static constexpr int STAND_RES = 512;
	static constexpr float BURN_YEARS = 10.0f; // the burn channel's span: 1 just burnt, near 0 this many years on
	static constexpr real_t STAND_SIZE = 256.0;
	Ref<ImageTexture> stand_texture;
	Vector2 stand_origin = Vector2(1e30, 1e30);
	uint64_t stand_generation = UINT64_MAX;
	ObjectID stand_id;
	bool stand_published = false;
	LocalVector<uint8_t> stand_trail;
	LocalVector<float> stand_rooting;
	LocalVector<float> stand_burn; // years since it burnt (-1 never), every 2 m
	uint64_t stand_burn_generation = UINT64_MAX;
	bool stand_fire = false;
	bool stand_any = false;
	bool stand_any_burn = false;
	void _update_stand_map(const Vector3 &p_camera);
	bool _raster_stand(class WorldStand *st, const Vector2 &origin, real_t texel);
	void _unpublish_stand_map();
	// The relief contract (WorldReliefProvider, WorldGround.relief_at) and its GPU map for placers: terrain_relief_map
	// (RG16F: r the drawn height over the heightfield in m, g the relief's share) over terrain_relief_rect, a
	// RELIEF_SIZE square round the camera at RELIEF_RES texels.
	static constexpr int RELIEF_RES = 256;
	static constexpr real_t RELIEF_SIZE = 128.0;
	Ref<ImageTexture> relief_texture;
	Vector2 relief_origin = Vector2(1e30, 1e30);
	uint64_t relief_key = 0;
	// A touch-up (_refresh_area) redraws only its area of both maps: relief_dirty (landscape space) covers the chunk
	// generations relief_dirty_gens, from the maps built at relief_gens. A step of the camera draws only the rows and
	// columns the maps come onto. Any other change redraws them whole.
	Rect2 relief_dirty;
	uint64_t relief_gens = 0;
	uint64_t relief_dirty_gens = 0;
	Vector<uint8_t> relief_data; // RG16F texels, kept for the redraws
	// The rows and columns of the next step, drawn over many frames while the map of the last step stays in use: their
	// texels in the order of relief_next_areas. Good for relief_next_key alone.
	static constexpr real_t RELIEF_STEP = 16.0;
	static constexpr int RELIEF_FRAME_TEXELS = 256;
	Vector2 relief_next_origin = Vector2(1e30, 1e30);
	uint64_t relief_next_key = 0;
	LocalVector<Rect2i> relief_next_areas;
	LocalVector<uint16_t> relief_next;
	int relief_next_done = 0;
	void _relief_texel(const Vector2 &p_origin, int p_x, int p_z, uint16_t *r_texel) const;
	bool _relief_step(const Vector2 &p_origin, const Vector2i &p_move, uint64_t p_key, const Vector2 &p_camera);
	Vector<uint8_t> cliff_data; // R8 texels
	Vector<float> cliff_foot;
	Vector2 cliff_org = Vector2(1e30, 1e30);
	uint64_t _relief_gens() const;
	void _relief_changed(const Rect2 &p_area); // WorldGround.relief_changed over it (world space)
	bool relief_published = false;
	bool relief_registered = false;
	void _update_relief_map(const Vector3 &p_camera);
	void _unpublish_relief_map();
	void _clear_relief_map();
	// p_steps: the terracettes' too. r_drawn: the drawn face point the relief pushes out to (landscape space) and its
	// metres up per metre out (tan slope), for the recess; r_drawn_tan 0 where no relief reaches. r_limits: what
	// _cliff_scale_limit and _bank_scale_limit hold the scales to; left as it is where that relief doesn't reach.
	Vector2 _relief_at_local(const Vector3 &p_local, bool p_steps = true, Vector3 *r_drawn = nullptr, real_t *r_drawn_tan = nullptr, Vector3 *r_drawn_dir = nullptr, Vector2 *r_limits = nullptr) const;
	Vector2 _relief_at_global(const Vector3 &p_position, bool p_steps, bool p_recess, Vector2 *r_limits) const;
	// The cliff relief's share (its face weight, 0..1) over a wider square for the terrain material (no soil on a
	// shelf between walls): terrain_cliff_map (R8) over terrain_cliff_rect, CLIFF_MAP_SIZE round the camera at
	// CLIFF_MAP_RES texels, rebuilt with the relief map.
	static constexpr int CLIFF_MAP_RES = 256;
	static constexpr real_t CLIFF_MAP_SIZE = 512.0;
	Ref<ImageTexture> cliff_map_texture;
	Ref<ImageTexture> cliff_foot_texture; // terrain_cliff_foot_map: the foot's height under each cliff texel
	bool cliff_map_published = false;
	// p_keep: the ground changed only in p_dirty (landscape space, empty for nowhere) since the map was drawn.
	void _update_cliff_map(const Vector2 &p_center, bool p_keep, const Rect2 &p_dirty);
	void _unpublish_cliff_map();
	void _clear_cliff_map();
	Array _get_relief_maps() const; // both maps' origins and texels, for tests
	void _clear_stand_map();
	// cliff_relief and the grid for meshes drawn over the landscape with the terrain material that carry no relief
	// data of their own (GroundSurface3D's patch): global terrain_cliff_relief = (metres, grid spacing, grid origin),
	// read in world space as the stand map is (the landscape is not moved).
	Vector4 cliff_published;
	// The last values any landscape published to those globals (globals cannot be read back outside the editor), for
	// GroundSurface3D, which works out the landscape's grid-node normals under its patch for the material.
	static inline Vector4 last_cliff_relief;
	static inline Vector4 last_bank_relief;
	Vector4 bank_published = Vector4(-1.0, -1.0, -1.0, -1.0); // terrain_bank_relief: the bank relief, the terracettes' share, view_k, view_ortho
	real_t view_k = 0.0; // the last pick's pixels per metre at distance 1
	bool view_ortho = false;
	void _publish_cliff_relief(bool p_clear = false);

	// Streaming.
	ObjectID stream_source; // the TerrainGenerator3D read from worker threads
	float detail_estimate = 0.0f; // added to the errors of chunks not read in full
	int coarse_chunks = 0; // chunks not read in full
	LocalVector<uint8_t> need; // per chunk: 3 needed before the first frame, 2 needed by the view, 1 not read, 0 read
	LocalVector<HeightJob> height_jobs;
	WorkerThreadPool::GroupID height_group = -1;
	LocalVector<MeshJob> mesh_jobs;
	WorkerThreadPool::GroupID mesh_group = -1;
	std::atomic<bool> mesh_cancel{ false }; // _cancel_meshes: jobs not started return at once, cliff builds stop part way
	Rect2 refresh_pending; // ground a source's touch-ups changed, read again on the next idle frame (global x, z)
	LocalVector<int> target_lod; // levels and masks shown when mesh_jobs finish
	LocalVector<int> target_mask;
	LocalVector<uint32_t> target_tiles; // tiles shown when mesh_jobs finish: k << 28 | depth << 24 | index (k > 0: a batch)
	LocalVector<int> target_tile_masks; // a tile's edge mask; a batch's offset into target_batch_masks
	LocalVector<uint8_t> target_batch_masks;
	// Batches (docs/ideas/steep-ranges.md, "Fewer draws"): chunks drawn inside one this pick, and the tiles (either
	// way) shown last, for the tiles' hysteresis.
	int batch_quads = 32;
	LocalVector<uint8_t> batched_flag;
	LocalVector<int> batched_list;
	// A set of quadtree tile ids ((depth << 24) | index) as one byte per cell per depth, with the list of those set
	// to clear them: the pick asks it tens of thousands of times, where a hash set cost milliseconds.
	struct TileSet {
		LocalVector<uint8_t> grid[16];
		LocalVector<uint32_t> list;
		_FORCE_INLINE_ bool has(uint32_t p_id) const {
			const uint32_t d = (p_id >> 24) & 15, i = p_id & 0xFFFFFF;
			return i < grid[d].size() && grid[d][i];
		}
		void insert(uint32_t p_id) {
			const uint32_t d = (p_id >> 24) & 15, i = p_id & 0xFFFFFF;
			if (grid[d].size() <= i) {
				grid[d].resize_initialized(MAX(i + 1, grid[d].size() * 2));
			}
			if (!grid[d][i]) {
				grid[d][i] = 1;
				list.push_back(p_id);
			}
		}
		void clear() {
			for (const uint32_t id : list) {
				grid[(id >> 24) & 15][id & 0xFFFFFF] = 0;
			}
			list.clear();
		}
	};
	TileSet shown_tiles;
	TileSet pick_bad; // the pick's tiles that cannot merge
	TileSet pick_holed; // the pick's tiles over holes
	LocalVector<int> batch_slot[16]; // per depth, a unit's position by cell (-1: none)
	void _batch_draws();
	uint64_t _draw_key(uint32_t p_id, int p_mask) const;
	const uint8_t *_draw_masks(uint32_t p_id, int p_mask) const;
	void _release_chunk(int p_chunk);
	// The pick's sparse state: chunks drawn alone (and last pick's), per-chunk entries touched this pick (reset to
	// their defaults at the next), the tiles picked, the chunks the view needs read.
	LocalVector<int> drawn_chunks;
	LocalVector<int> prev_drawn_chunks;
	LocalVector<uint8_t> drawn_flag;
	LocalVector<int> touched;
	LocalVector<uint8_t> touched_flag;
	LocalVector<int> raw_l;
	LocalVector<int> need_list;
	// The tiles the pick draws, as one byte per cell per depth (with the list of those set, to clear them): the
	// restriction and edge masks ask "is a tile drawn over this cell" about a million times a pick in a 56 km world,
	// which a hash set answered in 17 ms.
	LocalVector<uint8_t> pick_grid[16];
	LocalVector<uint32_t> pick_list;
	LocalVector<int32_t> where_grid[16]; // the restriction's worklist: drawn tile -> its index (-1 none)
	_FORCE_INLINE_ bool _pt_has(uint32_t p_id) const {
		const uint32_t d = (p_id >> 24) & 15, i = p_id & 0xFFFFFF;
		return i < pick_grid[d].size() && pick_grid[d][i];
	}
	void _pt_insert(uint32_t p_id) {
		const uint32_t d = (p_id >> 24) & 15, i = p_id & 0xFFFFFF;
		if (pick_grid[d].size() <= i) {
			pick_grid[d].resize_initialized(MAX(i + 1, tiles[d].size()));
		}
		if (!pick_grid[d][i]) {
			pick_grid[d][i] = 1;
			pick_list.push_back(p_id);
		}
	}
	void _pt_erase(uint32_t p_id) {
		const uint32_t d = (p_id >> 24) & 15, i = p_id & 0xFFFFFF;
		if (i < pick_grid[d].size()) {
			pick_grid[d][i] = 0;
		}
	}
	void _pt_clear() {
		for (const uint32_t id : pick_list) {
			_pt_erase(id);
		}
		pick_list.clear();
	}
	HashSet<int> page_set; // chunks holding a page
	// Chunks holding their own heights that a touch-up changed (_refresh_area): read again on workers first of all,
	// their old heights drawn meanwhile.
	HashMap<int, Rect2> reread_pending; // and the area (landscape space) that changed in each
	int _ext_of(int p_chunk) const;
	int _cell_level(int p_depth, int p_x, int p_z) const;
	void _touch(int p_chunk);

	// Quadtree.
	bool lod_tree = true;
	int tree_depth = 0; // tiles at depths 1 to tree_depth
	static constexpr int MAX_TREE_DEPTH = 15;
	LocalVector<Tile> tiles[MAX_TREE_DEPTH + 1]; // per depth, tile_w x tile_h (depth 0 unused)
	int tile_w[MAX_TREE_DEPTH + 1] = {};
	int tile_h[MAX_TREE_DEPTH + 1] = {};
	HashMap<uint32_t, TileDraw> tile_draws; // tiles on screen
	int ref_level = 0; // the level whose grid points the tile errors are measured on (the streamed coarse grid)
	void _build_tiles(bool p_defer_geo = false);
	// Quick look: the tiles' own gaps measured on workers from the 4 m grid, once every block under a tile is exact
	// (0 until then: the rough ground is drawn from the tiles' chunk errors alone).
	struct TileJob {
		int depth = 0;
		int index = 0;
		float geo = 0.0f;
		bool done = false;
	};
	LocalVector<TileJob> tile_jobs;
	WorkerThreadPool::GroupID tile_group = -1;
	int tiles_pending = 0;
	bool tiles_scan = false;
	float _tile_geo(int p_depth, int p_index, bool p_coarse) const;
	void _tile_job_task(uint32_t p_index, void *p_userdata);
	void _launch_tiles();
	void _finish_tiles();
	void _cancel_tiles();
	void _tile_measure_task(uint32_t p_index, void *p_userdata);
	void _measure_tile(int p_depth, int p_index);
	void _refresh_tile_stats(int p_chunk);
	void _bump_chunk_gen(int p_chunk, float p_change = 1e9f);
	void _build_tile_surface(MeshJob &r_job) const;
	uint64_t _tile_key(int p_depth, int p_index, int p_mask) const;
	void _pick_tiles(const Vector3 &p_eye, bool p_ortho, real_t p_k);
	void _apply_target();
	void _ensure_instance(RID &r_instance, const Vector3 &p_corner);
	void _free_tile_draws();
	Vector3 _tile_corner(int p_depth, int p_index) const;

	uint64_t mesh_builds = 0;
	uint64_t mesh_builds_late = 0; // of those, on the main thread as the level was shown, for want of the mesh
	uint64_t picks = 0;
	uint64_t occluder_builds = 0;
	static constexpr int PICK_PARTS = 13;
	bool pick_restrict_scan = false; // the restriction by scanning every tile until nothing changes (check_pick)
	bool have_pick_args = false;
	// Frame coherence (as ROAM defers a node's recompute until the camera could have crossed its threshold;
	// Duchaineau et al. 1997): every decision a pick makes flips at one eye-to-box distance, and that distance moves at
	// most as far as the eye, so no pick is needed until the eye has moved pick_slack from where the last one stood.
	// The view's rotation never enters a pick.
	real_t pick_slack = 0.0;
	Vector3 pick_eye;
	uint64_t pick_skips = 0;
	_FORCE_INLINE_ void _slack(real_t p_dist, real_t p_flip) {
		pick_slack = MIN(pick_slack, Math::abs(p_dist - p_flip));
	}
	int pick_counts[3] = {};
	Vector3 last_pick_eye;
	bool last_pick_ortho = false;
	real_t last_pick_k = 0.0;
	double pick_parts[PICK_PARTS] = {};
	uint64_t occluder_uploads = 0;
	double last_occluder_usec = 0.0;

	uint64_t lod_switches = 0;
	uint64_t chunks_streamed = 0;
	double last_build_msec = 0.0;
	double last_relief_msec = 0.0;
	double last_refresh_wait_msec = 0.0; // of last_refresh_msec: the unfinished mesh and height jobs
	double last_refresh_msec = 0.0; // the last touch-up area read again (_refresh_area)
	int last_refresh_chunks = 0;
	double last_source_msec = 0.0; // heights from the source
	double last_measure_msec = 0.0; // level errors
	double last_update_usec = 0.0; // main thread time of the last level pick
	double last_apply_usec = 0.0; // main thread time to hand built meshes to the renderer

	float _h(int p_x, int p_z) const;
	Vector3 _normal(int p_x, int p_z) const;
	Vector3 _normal_eval(int p_x, int p_z) const; // _normal without the cliff build's cache
	Vector3 _normal_central(int p_x, int p_z) const;
	Vector3 _normal_central_at(real_t p_x, real_t p_z) const;
	Vector3 _normal_at(real_t p_x, real_t p_z) const; // bilinear, in grid units
	float _cliff_offset(const Vector3 &p_world, real_t p_steep, real_t p_relief, bool p_joints = true) const; // p_steep: relief scale times the face's tan(slope)
	static float _joint_offset(const Vector3 &p, real_t p_steep);
	float _bank_offset(const Vector3 &p_world) const;
	// The face weights for a heightfield normal: x the cliff's (cliff_relief), y the bank's (bank_relief), each 0..1.
	static Vector2 _relief_weights(const Vector3 &p_normal);
	Vector2 _relief_weights_at(real_t p_fx, real_t p_fz) const;
	real_t _relief_fold_scale(real_t p_x, real_t p_z) const; // grid units
	real_t _cliff_scale(const Vector3 &p, real_t p_k, real_t p_tan) const;
	real_t _bank_scale(const Vector3 &p, real_t p_k, real_t p_tan) const;
	real_t _cliff_scale_limit(const Vector3 &p, real_t p_tan) const; // _cliff_scale's bound, whatever p_k
	real_t _bank_scale_limit(const Vector3 &p, real_t p_tan) const;
	// What _cliff_point reads at a point besides the point itself, kept so the mesh build reads each once per vertex.
	struct ReliefFrame {
		Vector3 n; // _normal_at
		real_t ml = 0.0; // its length in plan
		Vector2 w; // _relief_weights_at
		real_t fold = 1.0; // _relief_fold_scale
		real_t cliff_limit = -1.0; // _cliff_scale_limit, -1 until read
		real_t bank_limit = -1.0;
		bool has_n = false;
		bool has_w = false;
	};
	void _relief_frame_weights(real_t p_fx, real_t p_fz, ReliefFrame &r_frame) const;
	Vector3 _cliff_point(const Vector3 &p_world, real_t p_weight_scale) const;
	Vector3 _cliff_point_framed(const Vector3 &p_world, real_t p_weight_scale, ReliefFrame &r_frame) const;
	// The cliff kit's recess (WorldGround.recess_at, docs/ideas/rocks.md "Cliff kit recess contract"): a drawn point c
	// (landscape space) on the face whose heightfield normal is p_n, moved back along its horizontal normal by depth x
	// share x p_keep; r_share the share. recess_on and recess_xform are set on the main thread before mesh jobs run.
	Vector3 _recessed(const Vector3 &p_c, const Vector3 &p_n, real_t p_keep, real_t *r_share = nullptr) const;
	bool recess_on = false;
	Transform3D recess_xform;
	void _on_recess_changed(const AABB &p_box);
	void _build_cliff_surface(MeshJob &r_job) const;
	const LocalVector<int> &_indices(int p_level, int p_mask);
	void _crease_indices(int p_cx, int p_cz, int p_level, int p_mask, LocalVector<int> &r_indices) const;
	void _crease_indices_at(int p_gx, int p_gz, int p_step, int p_level, int p_mask, LocalVector<int> &r_indices) const;
	void _measure(const float *p_h, int p_stride, float *r_error, float &r_min, float &r_max, int p_lattice = 1, SteepCells *r_steep = nullptr) const;
	void _measure_chunk(int p_cx, int p_cz);
	uint64_t _mesh_key(int p_chunk, int p_level, int p_mask) const;
	void _build_surface(MeshJob &r_job) const;
	void _free_instances();
	void _create_instances();
	void _update_transforms();
	void _apply_material();
	void _evict(bool p_all);
	Camera3D *_camera() const;
	bool _read_lod_quality();
	int _triangles_in_view() const;
	bool _pick_lods(const Transform3D &p_camera, const Projection &p_projection, real_t p_viewport_height);
	void _set_chunk_mesh(int p_chunk, int p_level, int p_mask);
	void _measure_task(uint32_t p_index, void *p_userdata);
	void _height_task(uint32_t p_index, void *p_userdata);
	void _mesh_task(uint32_t p_index, void *p_userdata);
	void _coarse_task(uint32_t p_row, void *p_userdata);
	void _fill_task(uint32_t p_row, void *p_userdata);
	const TerrainGenerator3D *_stream_generator() const;
	void _start_heights(const LocalVector<int> &p_chunks, bool p_wait);
	void _read_chunks(const LocalVector<int> &p_chunks); // in full, now, on worker threads
	void _launch_heights();
	void _finish_heights(bool p_wait);
	void _launch_meshes(bool p_wait);
	void _finish_meshes(bool p_wait);
	void _wait_all();
	void _on_source_changing();
	Node3D *_collision_node() const;
	void _update_collision();
	void _collision_tile(int p_chunk, bool p_relief);
	void _free_collision(int p_chunk);
	void _free_all_collision();
	void _update_lods(const Transform3D &p_camera, const Projection &p_projection, real_t p_viewport_height, int p_read);

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	static Vector4 get_last_cliff_relief() { return last_cliff_relief; } // terrain_cliff_relief as last published
	static Vector4 get_last_bank_relief() { return last_bank_relief; } // terrain_bank_relief as last published
	void set_source(const NodePath &p_path);
	void set_auto_rebuild(bool p_enable);
	bool is_auto_rebuild() const { return auto_rebuild; }
	Callable get_rebuild_button();
	PackedStringArray get_configuration_warnings() const override;
	NodePath get_source() const { return source; }
	void set_height_image(const Ref<Image> &p_image);
	Ref<Image> get_height_image() const { return height_image; }
	void set_origin(const Vector2 &p_origin) { origin = p_origin; }
	Vector2 get_origin() const { return origin; }
	void set_spacing(real_t p_spacing) {
		spacing = MAX(p_spacing, real_t(0.05));
		_bump_height_gen();
	}
	real_t get_spacing() const { return spacing; }
	void set_chunk_quads(int p_quads);
	int get_chunk_quads() const { return chunk_quads; }
	void set_lod_levels(int p_levels) { lod_levels = CLAMP(p_levels, 1, 8); }
	int get_lod_levels() const { return lod_levels; }
	void set_lod_error(real_t p_pixels);
	void set_batch_quads(int p_quads);
	int get_batch_quads() const { return batch_quads; }
	void set_lod_tree(bool p_enable);
	bool is_lod_tree() const { return lod_tree; }
	real_t get_lod_error() const { return lod_error; }
	void set_cliff_relief(real_t p_metres);
	real_t get_cliff_relief() const { return cliff_relief; }
	void set_bank_relief(real_t p_metres);
	real_t get_bank_relief() const { return bank_relief; }
	void set_terracette_relief(real_t p_share);
	real_t get_terracette_relief() const { return terracette_relief; }
	Vector2 contract_relief_at(const Vector3 &p_position, bool p_steps = true, bool p_recess = true) const override;
	Vector2 contract_relief_and_limits_at(const Vector3 &p_position, Vector2 &r_limits) const override;
	float contract_cliff_share_at(const Vector3 &p_position) const override;
	const Object *contract_relief_object() const override { return this; }
	void contract_relief_state(void (*p_add)(void *p_user, const void *p_data, size_t p_size), void *p_user) const override;
	Vector3 get_cliff_point(const Vector3 &p_global_position) const;
	void set_material(const Ref<Material> &p_material);
	Ref<Material> get_material() const { return material; }
	Ref<TerrainVirtualTexture> get_virtual_texture() const { return virtual_texture; }
	void set_cast_shadows(bool p_enable);
	bool is_casting_shadows() const { return cast_shadows; }
	void set_terrain_occluder(bool p_enable);
	bool check_occluder();
	bool check_pick();
	bool check_pick_fresh();
	bool is_terrain_occluder() const { return terrain_occluder; }
	void set_occluder_cell_chunks(int p_chunks);
	int get_occluder_cell_chunks() const { return occluder_cell_chunks; }
	int get_occluder_triangles() const { return occluder_triangles; }
	void set_camera(const NodePath &p_path) { camera_path = p_path; }
	NodePath get_camera() const { return camera_path; }
	void set_collision_enabled(bool p_enable);
	bool is_collision_enabled() const { return collision_enabled; }
	void set_collision_radius(real_t p_radius) { collision_radius = MAX(p_radius, real_t(0.0)); }
	real_t get_collision_radius() const { return collision_radius; }
	void set_collision_relief(bool p_enable);
	bool is_collision_relief() const { return collision_relief; }
	void set_collision_relief_radius(real_t p_radius) { collision_relief_radius = MAX(p_radius, real_t(0.0)); }
	real_t get_collision_relief_radius() const { return collision_relief_radius; }
	void set_collision_target(const NodePath &p_path) { collision_target = p_path; }
	NodePath get_collision_target() const { return collision_target; }
	void set_collision_layer(uint32_t p_layer);
	uint32_t get_collision_layer() const { return collision_layer; }
	void set_collision_mask(uint32_t p_mask);
	uint32_t get_collision_mask() const { return collision_mask; }
	void set_physics_material(const Ref<PhysicsMaterial> &p_material);
	Ref<PhysicsMaterial> get_physics_material() const { return physics_material; }
	void update_collision() { _update_collision(); }
	bool has_chunk_collision(const Vector2i &p_chunk) const;
	void set_stream_heights(bool p_enable) { stream_heights = p_enable; }
	void set_quick_look(int p_mode) { quick_look = CLAMP(p_mode, 0, 2); }
	int get_quick_look() const { return quick_look; }
	void set_height_pool_mb(real_t p_mb) { height_pool_mb = MAX(p_mb, real_t(0.0625)); }
	real_t get_height_pool_mb() const { return height_pool_mb; }
	bool is_streaming_heights() const { return stream_heights; }

	bool rebuild();
	void clear();
	void update_lods(const Transform3D &p_camera, const Projection &p_projection, real_t p_viewport_height);
	void update_lods_from_camera();
	void load_all_heights();
	bool is_fully_loaded() const { return coarse_chunks == 0; }

	Vector2i get_chunk_grid() const { return Vector2i(cw, ch); }
	Vector2i get_grid_size() const { return Vector2i(vw, vh); } // the source's valid points (the grid repeats the last past them)
	int get_lod_count() const { return levels; }
	int get_hole_chunk_count() const { return chunk_holes.size(); }
	int get_hole_quad_count() const;
	int get_chunk_lod(const Vector2i &p_chunk) const;
	int get_drawn_tile_count() const { return int(tile_draws.size()); }
	PackedVector3Array get_drawn_triangles() const;
	int get_chunk_edge_mask(const Vector2i &p_chunk) const;
	real_t get_chunk_lod_error(const Vector2i &p_chunk, int p_level) const;
	bool is_chunk_loaded(const Vector2i &p_chunk) const;
	PackedVector3Array get_chunk_triangles(const Vector2i &p_chunk) const;
	real_t get_height(const Vector3 &p_position) const;
	void set_breaklines(const TypedArray<TerrainBreakline> &p_lines) { breaklines = p_lines; }
	TypedArray<TerrainBreakline> get_breaklines() const { return breaklines; }
	void set_breakline_levels(int p_levels) { breakline_levels = CLAMP(p_levels, 0, 8); }
	int get_breakline_levels() const { return breakline_levels; }
	int get_breakline_segment_count() const { return int(bl_segs.size()); }
	AABB get_aabb() const;
	Dictionary get_stats() const;

	// Run-time height edits (docs/ideas/landscape-runtime-edits.md). p_rect in world x z; p_heights (FORMAT_RF, or
	// RGF with g the blend weight) sampled bilinearly over it, cell-centred, NaN leaving a point alone; p_marks (r
	// disturbed soil, g scorch, 0..1) painted over the same rect; p_clear: WorldExclusion3D kinds kept off the points
	// whose ground moved more than p_clear_above m or that were marked. Applied between worker batches (within a
	// few frames); flush_edits() applies them at once.
	void edit_heights(const Rect2 &p_rect, const Ref<Image> &p_heights, EditMode p_mode = EDIT_ADD, real_t p_weight = 1.0, const Ref<Image> &p_marks = Ref<Image>(), uint32_t p_clear = 3, real_t p_clear_above = 0.05);
	// A surface burst crater (Glasstone and Dolan 1977, 6.70-6.75): apparent radius p_radius, apparent depth p_depth
	// (< 0: dry soil's 0.5 p_radius), lip and continuous ejecta to 2.15 p_radius.
	void add_crater(const Vector3 &p_position, real_t p_radius, real_t p_depth = -1.0, uint32_t p_clear = 3);
	void flush_edits();
	void clear_edits();
	bool has_height_edits() const { return has_edits.load(); }
	int get_edit_tile_count() const { return edit_tiles.size(); }
	int get_pending_edit_count() const { return edit_queue.size(); }
	real_t get_edit_offset(const Vector3 &p_position) const; // m the edits moved the ground there
	Vector2 get_edit_marks(const Vector3 &p_position) const; // (disturbed, scorch) there
	real_t get_source_height(const Vector3 &p_position) const; // get_height() without the edits
	PackedByteArray get_height_edits() const;
	void set_height_edits(const PackedByteArray &p_data);
	float contract_relief_edit_at(const Vector3 &p_position) const override;
	void exclusion_shapes(uint32_t p_kind, LocalVector<WorldExclusionShape> &r_shapes) const override;
	// The edits of the landscape drawing p_source (any landscape's when null) at a world point: x m, y disturbed, z
	// scorch; (0, 0, 0) none. For the terrain material's albedo_at.
	static Vector3 edits_for_source_at(const Object *p_source, const Vector3 &p_position);

	Landscape3D();
	~Landscape3D();
};

VARIANT_ENUM_CAST(Landscape3D::EditMode);
