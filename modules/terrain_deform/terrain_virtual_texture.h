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
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"

class RenderingDevice;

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
class TerrainVirtualTexture : public RefCounted {
	GDCLASS(TerrainVirtualTexture, RefCounted);

public:
	static constexpr int PAGE = 256;
	static constexpr int BORDER = 4;
	static constexpr int SLOT = PAGE + 2 * BORDER;
	static constexpr int WINDOW = 64;
	static constexpr int MAX_LEVELS = 16;
	static constexpr int LAYERS = 4; // the bake pass's outputs
	static constexpr int ATLASES = 6; // what the shader reads (see _render_frame's table)
	static constexpr int SLOT_BLOCKS = SLOT / 4; // BC blocks a side
	static constexpr double LEVEL0_TEXEL = 1.0 / 1024.0; // m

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
		int tan_width = 0;
		int tan_height = 0;
		float world_lo = 0.0f;
		float world_hi = 0.0f;
	};

private:
	struct Slot {
		uint64_t key = UINT64_MAX; // the page held, UINT64_MAX free
		uint64_t used = 0; // the last frame it was wanted
		bool baked = false;
		bool stale = false; // baked, still read, but the material changed since: baked again when the budget allows
	};
	struct Want {
		uint64_t key;
		float priority; // smaller first
	};

	int atlas_pages = 24; // per side
	int bake_budget = 16;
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
	bool levels_dirty = true;
	Vector4 published_params2;
	bool published_ready = false;
	bool ready = false; // every page of the coarsest level baked

	// Render thread (all RenderingDevice work happens there).
	RID rd_atlas[ATLASES]; // compressed: one per table entry; uncompressed: 0..3 the bake's layers, 4..5 unused
	RID rd_scratch[LAYERS];
	RID rd_scratch_depth; // R32F, the bake pass's fifth output
	RID rd_depth;
	RID rd_fb;
	RID rd_indirection; // RGBA8 64 x (64 x MAX_LEVELS), the levels one under the other: rg the slot, b 1 when baked
	RID rd_levels; // RGBA32F MAX_LEVELS x 1: xy the window's origin (m), z the page size (m), w 1 when present
	RID tex_atlas[ATLASES];
	bool rd_compressed = false;
	// GPU block compression (betsy, Godot's own importer shaders: BC1 colour, BC4 channels, stitched into BC3 / BC5).
	RID bc_shader[3]; // BC1, BC4, stitch
	RID bc_pipeline[3];
	RID bc_table; // BC1's 565 match tables
	RID bc_sampler;
	RID bc_tmp[2]; // RG32UI, a block per texel
	RID bc_out; // RGBA32UI, the stitched 16-byte blocks
	RID bc_set_bc1; // scratch 0 -> tmp 0
	RID bc_set_bc4[LAYERS][2]; // scratch i -> tmp j
	RID bc_set_stitch[2]; // (tmp 0, tmp 1) and (tmp 1, tmp 0) -> out
	bool _bc_init(RenderingDevice *p_rd);
	void _bc_page(RenderingDevice *p_rd, const Vector3 &p_to);
	void _bc_free(RenderingDevice *p_rd);
	RID tex_indirection;
	RID tex_levels;
	bool rd_created = false;

	static uint64_t _key(int p_level, const Vector2i &p_page) {
		return (uint64_t(p_level) << 56) | (uint64_t(uint32_t(p_page.x) & 0xFFFFFFF) << 28) | uint64_t(uint32_t(p_page.y) & 0xFFFFFFF);
	}
	static int _key_level(uint64_t p_key) { return int(p_key >> 56); }
	static Vector2i _key_page(uint64_t p_key) {
		// Sign-extend the 28-bit coordinates.
		int x = int((p_key >> 28) & 0xFFFFFFF);
		int y = int(p_key & 0xFFFFFFF);
		x = (x << 4) >> 4;
		y = (y << 4) >> 4;
		return Vector2i(x, y);
	}
	static double _texel(int p_level) { return LEVEL0_TEXEL * double(1 << p_level); }
	static double _page_size(int p_level) { return PAGE * _texel(p_level); }

	void _height_range(const Rect2 &p_rect, float &r_lo, float &r_hi) const;
	float _max_tan(const Rect2 &p_rect) const;
	void _render_frame(const PackedInt32Array &p_bakes, const PackedFloat64Array &p_bake_rects, const PackedByteArray &p_indirection, int p_dirty_levels, const PackedFloat32Array &p_levels, RID p_scenario, RID p_material, int p_atlas_pages, bool p_ready, const Vector4 &p_params2);
	void _render_free();

protected:
	static void _bind_methods();

public:
	void set_atlas_pages(int p_pages);
	int get_atlas_pages() const { return atlas_pages; }
	void set_bake_budget(int p_pages);
	void set_compress(bool p_compress);
	bool get_compress() const { return compress; }
	int get_bake_budget() const { return bake_budget; }
	void set_heights(const HeightGrid &p_heights);
	void set_anisotropy(float p_anisotropy) { anisotropy = CLAMP(p_anisotropy, 1.0f, float(2 * BORDER)); }
	void set_max_slope(float p_degrees) { max_slope_cos = Math::cos(Math::deg_to_rad(CLAMP(p_degrees, 0.0f, 89.0f))); }

	// Picks the pages the view wants, bakes the most wanted that are missing (within the budget) and publishes the
	// globals terrain_vt_*. p_projection and p_viewport_height give the pixel's angle.
	void update(RID p_scenario, RID p_material, const AABB &p_world, const Transform3D &p_camera, const Projection &p_projection, real_t p_viewport_height);
	// Pages under p_rect (world xz) are baked again (terrain edits, the stand map, cover and season changes).
	void invalidate(const Rect2 &p_rect);
	void invalidate_all();
	// Drops every page and the GPU resources, and turns the material's pages off.
	void clear();

	int get_resident_count() const { return resident.size(); }
	int get_level_count() const { return levels; }
	bool is_ready() const { return ready; }
	int get_baked_last_frame() const { return baked_last_frame; }
	int get_wanted_count() const { return wanted_last_frame; }

	int baked_last_frame = 0;
	int wanted_last_frame = 0; // pages the view wanted (more than the atlas holds: the rest read coarser levels)
	uint64_t baked_total = 0;

	~TerrainVirtualTexture();
};
