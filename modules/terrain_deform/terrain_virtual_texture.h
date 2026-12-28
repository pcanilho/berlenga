/**************************************************************************/
/*  terrain_virtual_texture.h                                             */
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

#include "core/math/aabb.h"
#include "core/math/projection.h"
#include "core/math/transform_3d.h"
#include "core/object/ref_counted.h"
#include "core/object/worker_thread_pool.h"
#include "core/os/mutex.h"
#include "core/templates/a_hash_map.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/templates/safe_refcount.h"

class RenderingDevice;

// TerrainVirtualTexture's render thread half: the atlases, the bake's targets and compression, and the sun read from the
// scene. Every queued call holds a reference to it, so with a separate render thread the landscape can go while calls are
// still queued; the textures are freed only on that thread, by the free() queued last.
class TerrainVirtualTextureGPU : public RefCounted {
	GDSOFTCLASS(TerrainVirtualTextureGPU, RefCounted);

public:
	static constexpr int PAGE = 256;
	static constexpr int BORDER = 8; // anisotropic footprints up to 2 x BORDER - 1 texels stay in the slot (set_anisotropy)
	static constexpr int SLOT = PAGE + 2 * BORDER;
	static constexpr int WINDOW = 64;
	static constexpr int MAX_LEVELS = 15; // the feedback's keys keep 15 for the ground reports
	static constexpr int LAYERS = 4; // the bake pass's colour outputs
	// + the relief (BAKE_OUTPUT4: the layer blend's height in metres off the undisplaced ground, the bake's fifth, R32F
	// output), packed into an RGBA8 page layer of its own (.r: RELIEF_RANGE metres about 0.5) for the second mip and
	// the BC4 encode (docs/ideas/tessellated-displacement.md, "Terrain displacement").
	static constexpr int PAGE_LAYERS = 5;
	static constexpr int RELIEF_LAYER = 4;
	static constexpr float RELIEF_RANGE = 0.5f; // metres the relief's 0..1 spans (TerrainMaterial3D decodes the same)
	static constexpr int ATLASES = 8; // what the shader reads (see frame()'s table); the last the relief (BC4)
	static constexpr int RELIEF_ATLAS = 7;
	static constexpr int COMPACT_ATLASES = 5; // the Mobile renderer's
	static constexpr int SIDES = 4; // side pages: +x, -x, +z, -z
	static constexpr int SIDE_HASH = 64; // the side pages' hash table, SIDE_HASH^2 entries
	static constexpr int SIDE_PROBES = 8;
	static constexpr int SLOT_BLOCKS = SLOT / 4; // BC blocks a side
	static_assert(SLOT % 8 == 0, "the second mip must sit on whole BC blocks");
	static constexpr double LEVEL0_TEXEL = 1.0 / 1024.0; // m
	static Vector3 side_normal(int p_side) { return p_side == 0 ? Vector3(1, 0, 0) : (p_side == 1 ? Vector3(-1, 0, 0) : (p_side == 2 ? Vector3(0, 0, 1) : Vector3(0, 0, -1))); }

	void frame(Ref<TerrainVirtualTextureGPU> p_self, const PackedInt32Array &p_bakes, const PackedFloat64Array &p_bake_rects, const PackedByteArray &p_indirection, int p_dirty_levels, const PackedFloat32Array &p_levels, const PackedFloat32Array &p_side_hash, RID p_scenario, RID p_material, const Vector3i &p_layout, bool p_ready, const Vector4 &p_params2);
	void release(Ref<TerrainVirtualTextureGPU> p_self);
	void sun_read(Ref<TerrainVirtualTextureGPU> p_self, RID p_scenario);
	bool is_created() const { return created.is_set(); }
	void set_group_size(int p_pages) { group_size.set(p_pages); }
	uint64_t get_bake_batches() const { return bake_batches.get(); } // groups of pages baked together, since the start
	// Written once, before created is set.
	String get_page_format() const { return !is_created() ? "" : (!rd_compressed ? "RGBA8" : (phone_blocks ? "ASTC" : "BC")); }
	Vector3 get_sun(); // any thread: the direction toward the sun a frame or two ago, zero without one

private:
	Mutex sun_mutex;
	Vector3 sun_seen;
	RID rd_atlas[ATLASES]; // compressed: one per table entry; uncompressed: 0..4 the page layers, 5..7 unused
	// What one page is baked and compressed in. A frame's pages take a lane each, up to LANES at once, so none waits for
	// another: they are all drawn, then all compressed step by step (docs/ideas/terrain-virtual-texture.md, "Pages baked
	// together"). A lane is about 2.5 MB.
	static constexpr int LANES = 4;
	struct Lane {
		RID scratch[PAGE_LAYERS]; // 0..3 the bake's colour outputs, 4 the packed relief (storage)
		RID scratch_depth; // R32F, the bake pass's fifth output
		RID depth;
		RID fb;
		// The atlases' second mip (van Waveren 2012; Call of Duty's terrain, Advances 2023): each layer's 2x2 box average
		// of the bake, so the hardware's trilinear filter blends a page with its own coarser octave.
		RID half[PAGE_LAYERS]; // RGBA8 SLOT / 2
		RID ds_set[PAGE_LAYERS]; // scratch i -> half i
		RID pk_set; // the relief's pack
		// Per mip: [0] the slot, [1] its half.
		RID pb_set[2][COMPACT_ATLASES]; // the atlas's layer -> its bc_out
		RID bc_tmp[2][ATLASES][2]; // per atlas: RG32UI, a block per texel
		RID bc_out[2][ATLASES]; // RGBA32UI, the stitched 16-byte blocks
		RID bc_set_bc1[2][ATLASES]; // a colour atlas's layer -> its tmp 0
		RID bc_set_bc4[2][ATLASES][2]; // the atlas's layer -> its tmp j
		RID bc_set_stitch[2][ATLASES]; // the atlas's tmps in block order -> its out
	};
	Lane lanes[LANES];
	SafeNumeric<uint64_t> bake_batches;
	SafeNumeric<int> group_size{ LANES };
	int lane_count = 1; // of them, made (LANES; fewer on a phone)
	RID rd_indirection; // RGBA8 64 x (64 x MAX_LEVELS), the levels one under the other: rg the slot, b 1 when baked
	RID rd_levels; // RGBA32F MAX_LEVELS x 1: xy the window's origin (m), z the page size (m), w 1 when present
	RID tex_atlas[ATLASES];
	bool rd_compressed = false;
	// The Mobile renderer's layout: four bake layers in five atlases, no relief (docs/ideas/terrain-virtual-texture.md,
	// "Pages on phones"). TerrainMaterial3D packs and reads the same under CURRENT_RENDERER == RENDERER_MOBILE.
	bool compact = false;
	int _layers() const { return compact ? LAYERS : PAGE_LAYERS; }
	int _atlases() const { return compact ? COMPACT_ATLASES : ATLASES; }
	// ASTC and EAC (terrain_page_blocks.h), where the GPU has them and no BC.
	bool phone_blocks = false;
	RID pb_shader[2]; // ASTC, EAC
	RID pb_pipeline[2];
	bool _phone_blocks_init(RenderingDevice *p_rd);
	// The pages in the first p_count lanes, into their places in the atlases.
	void _phone_blocks_pages(RenderingDevice *p_rd, int p_count, const Vector3 *p_to);
	void _half_mips(RenderingDevice *p_rd, int64_t p_list, int p_count); // p_list: a RenderingDevice::ComputeListID
	// GPU block compression (betsy, Godot's own importer shaders: BC1 colour, BC4 channels, stitched into BC3 / BC5).
	RID bc_shader[3]; // BC1, BC4, stitch
	RID bc_pipeline[3];
	RID bc_table; // BC1's 565 match tables
	RID bc_sampler;
	bool _bc_init(RenderingDevice *p_rd);
	void _bc_pages(RenderingDevice *p_rd, int p_count, const Vector3 *p_to);
	template <typename F>
	void _copy_pages(RenderingDevice *p_rd, int p_atlas, int p_count, const Vector3 *p_to, int p_side, F p_from);
	// The second mip (Lane::half).
	RID ds_shader;
	RID ds_sampler;
	RID ds_pipeline;
	// The relief's pack: the fifth output (R32F metres) into scratch 4's .r, before the second mip and the encode.
	RID pk_shader;
	RID pk_pipeline;
	void _relief_pack(RenderingDevice *p_rd, int64_t p_list, int p_count); // p_list: a RenderingDevice::ComputeListID
	bool _downsample_init(RenderingDevice *p_rd);
	void _downsample_free(RenderingDevice *p_rd);
	void _bc_free(RenderingDevice *p_rd);
	RID rd_side_hash; // RGBA32F SIDE_HASH^2: lateral, height and slab index, a = slot + 4096 (level * 4 + side), -1 empty
	RID tex_side_hash;
	RID tex_indirection;
	RID tex_levels;
	SafeFlag created; // the update asks from its own thread
};

// Runtime virtual texture of a landscape's ground material (docs/ideas/terrain-virtual-texture.md).
//
// The material's layer blend is drawn once into cached pages round the camera and every pass (raster colour, the
// depth pre-pass's normals, path-traced hits) reads the pages instead of running the blend.
// - Clipmap indirection (Tanner et al. 1998; Battlefield 3, Widmark GDC 2012): one level per mip, each a 64 x 64
//   window of pages centred on the camera. Level 0's texel is 1/1024 m (Far Cry 4 and Call of Duty's near density);
//   each level doubles it. The coarsest level covers the whole world and is always resident: the fallback for
//   rays and fast moves (Call of Duty's world sector, Advances 2023).
// - Residency by distance and frustum, no GPU feedback (Battlefield 3): a page is wanted where the pixel footprint
//   (distance x the pixel's angle) falls within its level's octave, at a quarter of the density outside the view
//   (path-traced bounces and shadows read there). Coarse levels bake first; a frame bakes at most bake_budget pages.
// - Pages are 256 texels with a 4-texel border (8x anisotropic filtering stays inside a page, van Waveren 2009),
//   baked by the material's own bake pass (RenderingServer.scenario_bake_material, IN_BAKE_PASS) with an
//   orthographic camera looking straight down, so they match the per-pixel look by construction.
// - Side pages for the steep faces (docs/ideas/terrain-virtual-texture.md, "Steep faces"): a page seen from above
//   stretches down a cliff, and the finer levels that would undo it cost (1 / cos)^2 the pages. Faces that look more
//   along x or z than up are paged in that axis's plane instead (the shader's dominant triplanar axis), baked by a
//   horizontal orthographic camera over a slab along the axis. A page there is keyed by its level, side, lateral and
//   height index and slab, found through a hash table (no clipmap: the faces are sparse), and holds the face's depth
//   in its slab so a pixel on another face of the same slab is never given it.
class TerrainVirtualTexture : public RefCounted {
	GDCLASS(TerrainVirtualTexture, RefCounted);

public:
	static constexpr int PAGE = TerrainVirtualTextureGPU::PAGE;
	static constexpr int BORDER = TerrainVirtualTextureGPU::BORDER;
	static constexpr int SLOT = TerrainVirtualTextureGPU::SLOT;
	static constexpr int WINDOW = TerrainVirtualTextureGPU::WINDOW;
	static constexpr int MAX_LEVELS = TerrainVirtualTextureGPU::MAX_LEVELS;
	static constexpr int LAYERS = TerrainVirtualTextureGPU::LAYERS;
	static constexpr int PAGE_LAYERS = TerrainVirtualTextureGPU::PAGE_LAYERS;
	static constexpr int RELIEF_LAYER = TerrainVirtualTextureGPU::RELIEF_LAYER;
	static constexpr float RELIEF_RANGE = TerrainVirtualTextureGPU::RELIEF_RANGE;
	static constexpr int ATLASES = TerrainVirtualTextureGPU::ATLASES;
	static constexpr int RELIEF_ATLAS = TerrainVirtualTextureGPU::RELIEF_ATLAS;
	static constexpr int SIDES = TerrainVirtualTextureGPU::SIDES;
	static constexpr int SIDE_HASH = TerrainVirtualTextureGPU::SIDE_HASH;
	static constexpr int SIDE_PROBES = TerrainVirtualTextureGPU::SIDE_PROBES;
	static constexpr int SLOT_BLOCKS = TerrainVirtualTextureGPU::SLOT_BLOCKS;
	static constexpr double LEVEL0_TEXEL = TerrainVirtualTextureGPU::LEVEL0_TEXEL;

	// The ground's height range under a rect (for a page's distance to the camera).
	struct HeightGrid {
		Rect2 rect;
		int width = 0;
		int height = 0;
		LocalVector<float> lo;
		LocalVector<float> hi;
		// The steepest rise over run on a finer grid over rect (tan_width x tan_height; empty: not known, pages go by
		// distance only).
		LocalVector<float> tan;
		LocalVector<uint8_t> face; // which ways the cell's steep faces look: bits +x, -x, +z, -z
		LocalVector<float> sub_lo; // each side's faces' height range: side k's at k x (tan_width x tan_height)
		LocalVector<float> sub_hi;
		int tan_width = 0;
		int tan_height = 0;
		float world_lo = 0.0f;
		float world_hi = 0.0f;
	};
	// What drew the raster's ground pixels since the start, by their reports: the full material, a page, or the page shader without
	// any page to read; and what they needed (report_need()).
	struct GroundDrawn {
		enum {
			FULL,
			PAGE,
			NO_PAGE,
		};
		uint64_t by[3] = {};
		uint64_t need[8] = {};
	};
	// A request or ground report of a page feedback readback, and how many of its cells (8 x 8 pixels) made it.
	struct RequestCount {
		uint64_t request;
		int cells;
	};
	// The ground's height range and steep faces' sides under a small rect, from the heights themselves (side pages
	// finer than the grid's cells).
	// The ground's height range, each side's steep faces' height range and which sides have any (bits +x, -x, +z,
	// -z) under a small rect.
	typedef void (*FineRangeFn)(void *p_userdata, const Rect2 &p_rect, float &r_lo, float &r_hi, float *r_side_lo, float *r_side_hi, uint8_t &r_face);

private:
	struct Slot {
		uint64_t key = UINT64_MAX; // the page held, UINT64_MAX free
		uint64_t used = 0; // the last frame it was wanted
		uint64_t asked = 0; // the last frame the page feedback had it, 0 never
		float priority = 0.0f; // its want's priority then (smaller first)
		float worth = 0.0f; // what it serves, in texels of a bake a frame, 0 where nothing asks for it
		bool baked = false;
		bool stale = false; // baked, still read, but the material changed since: baked again when the budget allows
	};
	struct Want {
		uint64_t key;
		float priority; // smaller first
		// By key where the priorities are equal: the order never hangs on the sort or on a hash table.
		_FORCE_INLINE_ bool operator<(const Want &p_other) const { return priority != p_other.priority ? priority < p_other.priority : key < p_other.key; }
	};

	int atlas_pages = 24; // per side
	int bake_budget = 16; // pages a frame at most
	int steady_budget = 16; // while most pixels have their page or the next coarser one (_bursts())
	static constexpr float BURST_SHARE = 0.25f;
	static constexpr uint64_t BURST_FRAMES = 30;
	uint64_t burst_until = 0;
	bool _bursts();
	Vector3 motion_cam;
	Vector3 motion; // the camera's, metres a frame
	float _page_speed(uint64_t p_key, const Vector3 &p_cam, double p_pix);
	bool compress = true; // BC3 / BC5 pages (6 bytes a texel) instead of 4 x RGBA8 (16)
	float anisotropy = 4.0f; // what the pages' 4-texel borders allow: at most 8
	float max_slope_cos = 0.6428f; // faces steeper than this (50 degrees) keep the blend per pixel
	int levels = 0; // 0..levels-1, the last the whole world
	Vector2i origin[MAX_LEVELS]; // each level's window, in its pages
	bool level_dirty[MAX_LEVELS] = {};
	LocalVector<Slot> slots;
	HashMap<uint64_t, int> resident; // page key -> slot
	LocalVector<int> free_slots;
	uint64_t frame = 0;
	AABB world;
	HeightGrid heights;
	// heights.tan's maxima over 2^k x 2^k cells, k from 0 (the cells themselves): a page's steepest face in a few reads.
	LocalVector<LocalVector<float>> tan_pyramid;
	LocalVector<Vector2i> tan_size;
	struct SideCell {
		uint8_t face = 0;
		float lo[SIDES] = { 1e30f, 1e30f, 1e30f, 1e30f };
		float hi[SIDES] = { -1e30f, -1e30f, -1e30f, -1e30f };
	};
	LocalVector<LocalVector<SideCell>> side_pyramid; // heights.face / sub_lo / sub_hi the same way
	FineRangeFn fine_range = nullptr;
	void *fine_userdata = nullptr;
	bool side_pages = true;
	bool paused = false; // the shader reads no page and nothing bakes (A/B within one launch); pages stay resident
	// GPU page feedback (PageFeedbackRD; Call of Duty's terrain, Advances 2023): the pages the colour pass asked for.
	// In view they come first; the distance rule's in-view pages only fill the slots left (prefetch).
	static constexpr uint64_t FEEDBACK_KEEP = 90; // frames an ask is remembered
	static constexpr uint64_t HELD_KEEP = 600; // frames after its last ask that a page in view gives way only to one that pays for its bake
	static constexpr uint64_t FEEDBACK_CELL_PIXELS = 64; // a readback samples one pixel in so many
	static constexpr float FEEDBACK_FADE = 0.9f; // of an ask's count, a readback
	static constexpr uint64_t MISSED_SETTLE = 20; // frames, about the ten readbacks FEEDBACK_FADE averages over
	float feedback_hit_pixels = 0.0f; // the pixels a frame a faded count of one stands for
	struct FeedbackEntry {
		float hits = 0.0f; // decayed count of the cells that asked for it
		uint64_t seen = 0; // the frame of the last readback that had it
	};
	// The pixels a page not held has cost since it was first asked for: a full atlas gives it another asked-for page's
	// place only once they would have paid for its bake (update()).
	struct MissedEntry {
		uint64_t texels = 0; // what its pixels cost for want of it, in texels of a bake, less what the page that would go served
		uint64_t since = 0; // the frame it was first asked for
		uint64_t seen = 0; // the frame it was last asked for
	};
	HashMap<uint64_t, MissedEntry> missed;
	void _missed_add(uint64_t p_key, uint64_t p_texels, uint64_t p_frames);
	float place_worth = 0.0f; // the worth of the page that would go next, 0 while a place goes free
	bool _missed_pays(uint64_t p_key) const;
	// What a pixel left to the full shader costs, in texels of a bake: 257 ns (1.6 ms for 0.3% of 1920 x 1080 less, 4090,
	// 24 Dec 2026) against 17.6 ns. Such pixels are scattered, so far more run than show, with the largest shader loaded for them.
	static constexpr uint64_t BLEND_PIXEL_TEXELS = 15;
	static uint64_t _next_coarser_key(uint64_t p_key, int p_base);
	bool feedback = true;
	real_t side_margin = 0.0; // m, set_side_margin()
	bool relief = false; // the material displaces by the pages' relief: the coarser pages it reads are wanted too
	// The ledges' horizons toward the sun in the pages (TerrainMaterial3D cliff_self_shadow): the pages with steep
	// ground bake again once the sun has turned SUN_STEP, a round at a time.
	static constexpr float SUN_STEP = 0.00873f; // half a degree, about the sun's disc
	bool ledge_shadow = false;
	Vector3 sun_baked; // what the pages bake for; zero before the first
	uint64_t sun_frame = 0; // when it was handed to the shader
	uint64_t sun_start = 0; // when the pages were last empty from the start
	bool sun_marked = true; // the pages were marked for it
	bool sun_ready = false; // every page held was baked with a horizon
	int stale_wanted = 0; // wanted pages waiting for a new bake, before this frame's
	Vector4 published_sun;
	void _sun_update(RID p_scenario);
	static constexpr int RELIEF_PARENTS = 3; // levels above an asked-for page (a rate of 2 to 16 pixels)
	bool feedback_active = false; // a readback with terrain requests is recent: the feedback leads
	uint64_t feedback_serial = 0;
	uint64_t feedback_data_frame = 0; // the frame the last readback with requests arrived
	int feedback_cells = 0; // requests in the last readback
	int feedback_cells_held = 0; // of those, the ones whose page was resident
	int feedback_cells_next = 0; // and the ones that read the next coarser page instead
	HashMap<uint64_t, FeedbackEntry> feedback_keys;
	struct Ask {
		float priority; // smaller first
		float worth; // as Slot::worth
	};
	AHashMap<uint64_t, Ask> asked; // this frame's wants by feedback, and the coarsest level's, with their priority

	// The view's work that only reads the ground runs on a worker between two updates (Unreal's virtual textures analyse
	// their feedback and gather the requests on tasks the same way): the walk over every level's pages for those within
	// the view's bands, and the count of a readback's requests, one per 8 x 8 pixels. update() takes both a frame later.
	// The walk's pages only fill the slots the asked-for ones leave, so a frame's delay is a prefetch come a frame late;
	// after a cut, or before the first pages, update() walks itself. A view that did not change keeps its walk.
	struct WalkView {
		Vector3 cam;
		Vector3 forward;
		Plane planes[6];
		int plane_count = 0;
		double pix = 0.0; // the output pixel's angle (rad)
		Rect2 plan; // the world's
		int base = 0;
		double c_floor = 0.0;
		bool sides = false;
		bool relief = false;
		uint32_t serial = 0; // range_serial
		bool operator==(const WalkView &p_other) const;
		bool is_cut_from(const WalkView &p_other) const;
		bool sees(const AABB &p_box) const;
	};
	static constexpr float IN_VIEW_OFFSET = 5e5f; // the priority of a page out of the view starts here
	struct Walk {
		WalkView view;
		LocalVector<Want> pages; // best first, each once
		AHashMap<uint64_t, float> priorities; // the same by key
		bool valid = false;
	};
	Walk walk;
	WalkView walk_view; // what the running task walks for
	bool walk_due = false;
	WorkerThreadPool::TaskID walk_task = WorkerThreadPool::INVALID_TASK_ID;
	LocalVector<uint64_t> requests_raw; // a readback on its way to the task
	AHashMap<uint64_t, int> requests_seen; // the task's own
	LocalVector<RequestCount> requests; // counted, for the next update
	void _walk_pages(const WalkView &p_view);
	// The asks by feedback (asked, feedback_*, missed, the ground counts) are the task's too, for the next update(): that
	// changes no page's place meanwhile, so they come out as if gathered there. Only an edit after the task is not in them:
	// the pages it spoiled lend their asks to the coarser ones an update later.
	bool asks_ready = false; // the task gathers, or gathered, them
	uint64_t asks_frame = 0; // the frame they are for
	uint64_t asks_turns = 1; // the feedback's turns then
	void _asks_gather(int p_base);
	void _walk_run(void *p_userdata);
	void _walk_launch(const WalkView &p_view);
	GroundDrawn ground_drawn;
	GroundDrawn stats_drawn_mark;
	int ground_needs[2][8] = {}; // Reports by renderer (raster, path traced) and need since the last statistics line.
	enum GroundHit { // What shades a path traced camera hit (tm_vt_report).
		HIT_PAGE,
		HIT_LAYERED,
		HIT_SHORT_COARSER,
		HIT_COARSER,
		HIT_NO_PAGE,
		HIT_MIXED,
		HIT_MAX,
	};
	int ground_hits[2][HIT_MAX] = {}; // On the landscape and round a character, since the last statistics line.
	LocalVector<RequestCount> ground_reports; // the last readback's reports on the shader the ground needs, each once
	LocalVector<RequestCount> ground_reports_due; // the task's own, for the next update
	void _feedback_take(int p_base);
	bool side_dirty = true;
	void _side_range(const Rect2 &p_rect, float *r_lo, float *r_hi, uint8_t &r_face) const;
	bool levels_dirty = true;
	Vector4 published_params2;
	bool published_ready = false;
	bool ready = false; // every page of the coarsest level baked
	// The bake pass's pipelines for this material are compiled (RenderingServer.scenario_bake_material_is_ready()).
	bool bake_ready = false;
	RID bake_ready_material;
	uint64_t bake_wait_from = 0;

	Ref<TerrainVirtualTextureGPU> gpu = memnew(TerrainVirtualTextureGPU);

	// Keys: level in bits 60..63, side + 1 in 57..59 (0 a page from above). From above: x and z page in 28 bits
	// each; a side page: lateral, height and slab index in 19 bits each.
	static uint64_t _key(int p_level, const Vector2i &p_page) {
		return (uint64_t(p_level) << 60) | (uint64_t(uint32_t(p_page.x) & 0xFFFFFFF) << 28) | uint64_t(uint32_t(p_page.y) & 0xFFFFFFF);
	}
	static uint64_t _side_key(int p_level, int p_side, int p_lat, int p_y, int p_slab) {
		return (uint64_t(p_level) << 60) | (uint64_t(p_side + 1) << 57) | (uint64_t(uint32_t(p_lat) & 0x7FFFF) << 38) | (uint64_t(uint32_t(p_y) & 0x7FFFF) << 19) | uint64_t(uint32_t(p_slab) & 0x7FFFF);
	}
	static int _key_level(uint64_t p_key) { return int(p_key >> 60); }
	static int _key_side(uint64_t p_key) { return int((p_key >> 57) & 7) - 1; } // -1 from above
	static Vector3i _key_side_page(uint64_t p_key) {
		int a = int((p_key >> 38) & 0x7FFFF), b = int((p_key >> 19) & 0x7FFFF), c = int(p_key & 0x7FFFF);
		a = (a << 13) >> 13;
		b = (b << 13) >> 13;
		c = (c << 13) >> 13;
		return Vector3i(a, b, c);
	}
	// The side pages' hash (the shader's tm_vt_hash, the same integer steps).
	static uint32_t _side_hash(int p_level, int p_side, int p_lat, int p_y, int p_slab) {
		uint32_t h = (uint32_t(p_lat) * 73856093u) ^ (uint32_t(p_y) * 19349663u) ^ (uint32_t(p_slab) * 83492791u) ^ (uint32_t(p_level * 4 + p_side) * 2654435761u);
		h ^= h >> 13;
		h *= 1540483477u;
		h ^= h >> 15;
		return h & uint32_t(SIDE_HASH * SIDE_HASH - 1);
	}
	static Vector2i _key_page(uint64_t p_key) {
		// Sign-extend the 28-bit coordinates.
		int x = int((p_key >> 28) & 0xFFFFFFF);
		int y = int(p_key & 0xFFFFFFF);
		x = (x << 4) >> 4;
		y = (y << 4) >> 4;
		return Vector2i(x, y);
	}
	static double _texel(int p_level) { return LEVEL0_TEXEL * double(1 << p_level); }
	// What a page covers in plan (its border included): from above its square, a side page its lateral by its slab.
	static Rect2 _page_plan(uint64_t p_key);
	// A side's face normal: +x, -x, +z, -z.
	static double _page_size(int p_level) { return PAGE * _texel(p_level); }

	void _height_range(const Rect2 &p_rect, float &r_lo, float &r_hi) const;
	float _max_tan(const Rect2 &p_rect) const;
	// What update() asks of the ground under a page, kept until the ground changes: the camera's window holds much the
	// same pages from frame to frame. One entry per place in a level's WINDOW x WINDOW, taken over by the page asking.
	struct PageRange {
		Vector2i page;
		uint32_t top = 0; // the serial lo, hi and tan were read at
		uint32_t side = 0; // the same for the sides
		float lo, hi, tan;
		float side_lo[SIDES], side_hi[SIDES];
		uint8_t face;
	};
	LocalVector<PageRange> page_ranges[MAX_LEVELS];
	uint32_t range_serial = 1;
	PageRange &_page_range(int p_level, const Vector2i &p_page);
	const PageRange &_page_range_top(int p_level, const Vector2i &p_page);
	const PageRange &_page_range_side(int p_level, const Vector2i &p_page);

protected:
	static void _bind_methods();

public:
	void set_atlas_pages(int p_pages);
	int get_atlas_pages() const { return atlas_pages; }
	void set_bake_budget(int p_pages, int p_steady = 0); // p_steady: 0 the same
	void set_bake_group_size(int p_pages) { gpu->set_group_size(p_pages); } // pages baked together, 1 to LANES
	void set_compress(bool p_compress);
	bool get_compress() const { return compress; }
	int get_bake_budget() const { return bake_budget; }
	void set_heights(const HeightGrid &p_heights);
	// The heights the fine range function reads have changed: every page's range is read again.
	void ranges_changed() {
		walk_finish();
		range_serial++;
	}
	// Waits for the worker that reads the ground: before the ground's grid or its heights are replaced.
	void walk_finish();
	// A footprint's level is the floor of its log2 size: its long axis is up to twice the anisotropy in that level's
	// texels, and the filter reaches half of it each way from the texel. Past BORDER it reads the next slot's page.
	void set_anisotropy(float p_anisotropy) { anisotropy = CLAMP(p_anisotropy, 1.0f, float(BORDER) - 0.5f); }
	void set_fine_range(FineRangeFn p_fn, void *p_userdata) {
		fine_range = p_fn;
		fine_userdata = p_userdata;
		ranges_changed();
	}
	void set_side_pages(bool p_enabled);
	void set_paused(bool p_paused) { paused = p_paused; }
	bool is_paused() const { return paused; }
	void set_feedback(bool p_feedback) { feedback = p_feedback; }
	void set_relief(bool p_relief) { relief = p_relief; }
	// How far, in metres, the ground drawn may lie off the mesh the pages are baked from (relief a patch round a character
	// follows more closely). A side page's slab can be thinner than that: it also holds what lies this far outside it,
	// where it would be empty.
	void set_side_margin(real_t p_margin) {
		if (side_margin != p_margin) {
			side_margin = p_margin;
			invalidate_all();
		}
	}
	void set_ledge_shadow(bool p_ledge_shadow) { ledge_shadow = p_ledge_shadow; }
	bool is_feedback() const { return feedback; }
	int get_feedback_count() {
		walk_finish();
		return feedback_active ? int(feedback_keys.size()) : 0;
	}
	void set_max_slope(float p_degrees) { max_slope_cos = Math::cos(Math::deg_to_rad(CLAMP(p_degrees, 0.0f, 89.0f))); }

	// Picks the pages the view wants, bakes the most wanted that are missing (within the budget) and publishes the
	// globals terrain_vt_*. p_projection and p_viewport_height (output pixels) give the pixel's angle;
	// p_render_scale is the 3D resolution scale (drawn over output).
	void update(RID p_scenario, RID p_material, const AABB &p_world, const Transform3D &p_camera, const Projection &p_projection, real_t p_viewport_height, real_t p_render_scale = 1.0);
	// Pages under p_rect (world xz) are baked again (terrain edits, the stand map, cover and season changes).
	void invalidate(const Rect2 &p_rect);
	void invalidate_geometry(const Rect2 &p_rect, real_t p_change);
	void invalidate_all();
	// Drops every page and the GPU resources, and turns the material's pages off.
	void clear();

	int get_resident_count() const { return resident.size(); }
	int get_level_count() const { return levels; }
	bool is_ready() const { return ready; }
	// Every page holds the ledges' horizon toward the sun, or none needs one: the page shader cannot march it.
	bool is_ledge_shadow_ready() const { return !ledge_shadow || sun_ready || sun_baked.is_zero_approx(); }
	int get_baked_last_frame() const { return baked_last_frame; }
	int get_wanted_count() const { return wanted_last_frame; }
	int get_capacity() const { return atlas_pages * atlas_pages; }
	// What the atlases hold: "BC", "ASTC" (with EAC) or "RGBA8"; empty until is_ready().
	String get_page_format() const { return gpu->get_page_format(); }
	// Of the pixels that asked for a page in the last readback, the share whose page was held (0..1); -1 while no
	// view asks.
	// The ground reports that came back this frame (TerrainMaterial3D tm_vt_report): a 16 m cell of the world's plan and
	// what the blend per pixel is needed for there: 0 nothing, 1 a page not held yet, 2 what no page holds, 3 a face its
	// page does not show, 4 ground not baked there.
	static constexpr real_t REPORT_CELL = 16.0;
	const LocalVector<RequestCount> &get_ground_reports() const { return ground_reports; }
	const GroundDrawn &get_ground_drawn() {
		walk_finish();
		return ground_drawn;
	}
	static bool next_coarser(); // rendering/terrain/virtual_texture/next_coarser
	static Vector2i report_cell(uint64_t p_report) { return _key_page(p_report); }
	static int report_need(uint64_t p_report) { return int((p_report >> 56) & 7); }
	static bool report_path_traced(uint64_t p_report) { return (p_report >> 59) & 1; }
	// tm_vt_report_patch(): the bit under the page's sign differs from it.
	static bool report_patch(uint64_t p_report) { return ((p_report >> 27) ^ (p_report >> 26)) & 1; }
	// tm_vt_report_short(), the same in x.
	static bool report_short(uint64_t p_report) { return ((p_report >> 55) ^ (p_report >> 54)) & 1; }
	float get_feedback_held_share() {
		walk_finish();
		return feedback_active && feedback_cells > 0 ? float(feedback_cells_held) / float(feedback_cells) : -1.0f;
	}

	int baked_last_frame = 0;
	int wanted_last_frame = 0; // pages the view wanted (more than the atlas holds: the rest keep the blend per pixel)
	int side_hash_dropped = 0; // resident side pages with no free entry within the probes
	uint64_t baked_total = 0;
	uint64_t stale_total = 0; // bakes of a held page in place (stale, or held unbaked)
	uint64_t stats_baked_mark = 0;
	uint64_t stats_batches_mark = 0;
	uint64_t stats_stale_mark = 0;

	~TerrainVirtualTexture();
};
