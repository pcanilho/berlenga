/**************************************************************************/
/*  terrain_virtual_texture.cpp                                           */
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


#include "terrain_virtual_texture.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/templates/sort_array.h"
#include "servers/rendering/rendering_device.h"
#include "servers/rendering/rendering_device_binds.h"
#include "servers/rendering/rendering_server.h"

// Betsy's block compressors (Godot's texture importer), built into this module where the importer is not.
#include "modules/betsy/alpha_stitch.glsl.gen.h"
#include "modules/betsy/bc1.glsl.gen.h"
#include "modules/betsy/bc4.glsl.gen.h"
#include "modules/betsy/betsy_bc1.h"

namespace {
struct WantSort {
	_FORCE_INLINE_ bool operator()(const Vector2 &a, const Vector2 &b) const { return a.x < b.x; }
};
} // namespace

void TerrainVirtualTexture::set_compress(bool p_compress) {
	if (p_compress == compress) {
		return;
	}
	clear();
	compress = p_compress;
}

void TerrainVirtualTexture::set_atlas_pages(int p_pages) {
	p_pages = CLAMP(p_pages, 4, 255);
	if (p_pages == atlas_pages) {
		return;
	}
	clear();
	atlas_pages = p_pages;
}

void TerrainVirtualTexture::set_bake_budget(int p_pages) {
	bake_budget = MAX(p_pages, 1);
}

void TerrainVirtualTexture::set_heights(const HeightGrid &p_heights) {
	heights = p_heights;
	tan_pyramid.clear();
	tan_size.clear();
	if (heights.tan_width <= 0 || heights.tan_height <= 0 || heights.tan.size() != uint32_t(heights.tan_width * heights.tan_height)) {
		return;
	}
	LocalVector<float> base;
	base.resize(heights.tan.size());
	for (uint32_t i = 0; i < base.size(); i++) {
		base[i] = heights.tan[i];
	}
	tan_pyramid.push_back(std::move(base));
	tan_size.push_back(Vector2i(heights.tan_width, heights.tan_height));
	while (tan_size[tan_size.size() - 1].x > 1 || tan_size[tan_size.size() - 1].y > 1) {
		const LocalVector<float> &f = tan_pyramid[tan_pyramid.size() - 1];
		const Vector2i fs = tan_size[tan_size.size() - 1];
		const Vector2i cs((fs.x + 1) / 2, (fs.y + 1) / 2);
		LocalVector<float> c;
		c.resize(cs.x * cs.y);
		for (int z = 0; z < cs.y; z++) {
			for (int x = 0; x < cs.x; x++) {
				float m = 0.0f;
				for (int k = 0; k < 4; k++) {
					const int fx = 2 * x + (k & 1), fz = 2 * z + (k >> 1);
					if (fx < fs.x && fz < fs.y) {
						m = MAX(m, f[fz * fs.x + fx]);
					}
				}
				c[z * cs.x + x] = m;
			}
		}
		tan_pyramid.push_back(std::move(c));
		tan_size.push_back(cs);
	}
}

// The steepest face under p_rect (rise over run) from the pyramid: the level where the rect spans at most 4 x 4
// entries. -1 when the slopes are not known.
float TerrainVirtualTexture::_max_tan(const Rect2 &p_rect) const {
	if (tan_pyramid.is_empty()) {
		return -1.0f;
	}
	const Vector2 cell = heights.rect.size / Vector2(heights.tan_width, heights.tan_height);
	const Vector2 a = (p_rect.position - heights.rect.position) / cell;
	const Vector2 b = (p_rect.get_end() - heights.rect.position) / cell;
	int k = 0;
	while (k + 1 < int(tan_pyramid.size()) && (int(Math::floor(b.x)) >> k) - (int(Math::floor(a.x)) >> k) > 3) {
		k++;
	}
	while (k + 1 < int(tan_pyramid.size()) && (int(Math::floor(b.y)) >> k) - (int(Math::floor(a.y)) >> k) > 3) {
		k++;
	}
	const Vector2i sz = tan_size[k];
	const int x0 = CLAMP(int(Math::floor(a.x)) >> k, 0, sz.x - 1), x1 = CLAMP(int(Math::floor(b.x)) >> k, 0, sz.x - 1);
	const int z0 = CLAMP(int(Math::floor(a.y)) >> k, 0, sz.y - 1), z1 = CLAMP(int(Math::floor(b.y)) >> k, 0, sz.y - 1);
	float m = 0.0f;
	for (int z = z0; z <= z1; z++) {
		for (int x = x0; x <= x1; x++) {
			m = MAX(m, tan_pyramid[k][z * sz.x + x]);
		}
	}
	return m;
}

void TerrainVirtualTexture::_height_range(const Rect2 &p_rect, float &r_lo, float &r_hi) const {
	r_lo = heights.world_lo;
	r_hi = heights.world_hi;
	if (heights.width <= 0 || heights.height <= 0 || heights.rect.size.x <= 0.0 || heights.rect.size.y <= 0.0) {
		return;
	}
	const Vector2 cell = heights.rect.size / Vector2(heights.width, heights.height);
	const int x0 = CLAMP(int(Math::floor((p_rect.position.x - heights.rect.position.x) / cell.x)), 0, heights.width - 1);
	const int z0 = CLAMP(int(Math::floor((p_rect.position.y - heights.rect.position.y) / cell.y)), 0, heights.height - 1);
	const int x1 = CLAMP(int(Math::floor((p_rect.get_end().x - heights.rect.position.x) / cell.x)), 0, heights.width - 1);
	const int z1 = CLAMP(int(Math::floor((p_rect.get_end().y - heights.rect.position.y) / cell.y)), 0, heights.height - 1);
	if ((x1 - x0 + 1) * (z1 - z0 + 1) > 64) {
		return; // a coarse page: the world's range is near enough for its distance
	}
	float lo = 1e30f, hi = -1e30f;
	for (int z = z0; z <= z1; z++) {
		for (int x = x0; x <= x1; x++) {
			lo = MIN(lo, heights.lo[z * heights.width + x]);
			hi = MAX(hi, heights.hi[z * heights.width + x]);
		}
	}
	if (lo <= hi) {
		r_lo = lo;
		r_hi = hi;
	}
}

void TerrainVirtualTexture::update(RID p_scenario, RID p_material, const AABB &p_world, const Transform3D &p_camera, const Projection &p_projection, real_t p_viewport_height) {
	if (p_scenario.is_null() || p_material.is_null() || p_world.size.x <= 0.0 || p_world.size.z <= 0.0 || p_viewport_height <= 0.0) {
		return;
	}
	if (slots.size() != uint32_t(atlas_pages * atlas_pages)) {
		slots.clear();
		slots.resize(atlas_pages * atlas_pages);
		free_slots.clear();
		for (int i = int(slots.size()) - 1; i >= 0; i--) {
			free_slots.push_back(i);
		}
		resident.clear();
		ready = false;
		levels_dirty = true;
		for (int l = 0; l < MAX_LEVELS; l++) {
			level_dirty[l] = true;
		}
	}
	// Only the world's plan sets the pages; its height range moves with the ground's heights (read every 30 frames)
	// and must not drop them.
	const Rect2 plan(p_world.position.x, p_world.position.z, p_world.size.x, p_world.size.z);
	const Rect2 old_plan(world.position.x, world.position.z, world.size.x, world.size.z);
	if (!plan.is_equal_approx(old_plan)) {
		// A new world: its coarsest level is the smallest whose pages cover it 8 x 8 or fewer. No old page is read.
		invalidate(Rect2(-1e9, -1e9, 2e9, 2e9));
		world = p_world;
		const double extent = MAX(world.size.x, world.size.z);
		levels = MAX_LEVELS;
		for (int l = 0; l < MAX_LEVELS; l++) {
			if (Math::ceil(extent / _page_size(l)) <= 8.0) {
				levels = l + 1;
				break;
			}
		}
		const int base = levels - 1;
		origin[base] = Vector2i(int(Math::floor(world.position.x / _page_size(base))), int(Math::floor(world.position.z / _page_size(base))));
		level_dirty[base] = true;
		levels_dirty = true;
	}
	world = p_world;
	frame++;

	const int base = levels - 1;
	const Vector3 cam = p_camera.origin;
	// The pixel's angle (rad): the footprint at distance d is d * pix across the view.
	const double pix = 2.0 / (Math::abs(double(p_projection.columns[1][1])) * double(p_viewport_height));
	const Vector<Plane> planes = p_projection.get_projection_planes(p_camera);

	LocalVector<Vector2> wants; // x priority, y index into want_keys
	LocalVector<uint64_t> want_keys;
	auto want = [&](uint64_t p_key, float p_priority) {
		wants.push_back(Vector2(p_priority, float(want_keys.size())));
		want_keys.push_back(p_key);
	};

	// The coarsest level: the whole world, always.
	{
		const double ps = _page_size(base);
		const int x0 = int(Math::floor(world.position.x / ps)), z0 = int(Math::floor(world.position.z / ps));
		const int x1 = int(Math::floor((world.position.x + world.size.x) / ps)), z1 = int(Math::floor((world.position.z + world.size.z) / ps));
		for (int z = z0; z <= z1; z++) {
			for (int x = x0; x <= x1; x++) {
				want(_key(base, Vector2i(x, z)), -1e9f);
			}
		}
	}
	for (int l = 0; l < base; l++) {
		const double t = _texel(l);
		const double ps = _page_size(l);
		const Vector2i o(int(Math::floor(cam.x / ps)) - WINDOW / 2, int(Math::floor(cam.z / ps)) - WINDOW / 2);
		if (o != origin[l]) {
			origin[l] = o;
			level_dirty[l] = true;
			levels_dirty = true;
		}
		// Wanted in view while the footprint (d * pix) lies within [t / 2, 2t): the shader blends this level with
		// the next finer and the next coarser across those octaves. Outside the view at a quarter of the density.
		// A slope's footprint in plan is shorter down its fall line by its cosine and the shader takes the finer
		// level from that (within the anisotropy): a steep page is wanted out to 1 / cos farther. The faces past
		// max_slope keep the blend per pixel, so no page goes finer than that slope's.
		const double c_floor = MAX(double(max_slope_cos), 1.0 / double(anisotropy));
		const double d_far = 2.0 * t / (pix * c_floor);
		// Pages within d_far of the camera in xz, inside the window and the world.
		const int px0 = MAX(o.x, int(Math::floor((cam.x - d_far) / ps)));
		const int px1 = MIN(o.x + WINDOW - 1, int(Math::floor((cam.x + d_far) / ps)));
		const int pz0 = MAX(o.y, int(Math::floor((cam.z - d_far) / ps)));
		const int pz1 = MIN(o.y + WINDOW - 1, int(Math::floor((cam.z + d_far) / ps)));
		const int wx0 = int(Math::floor(world.position.x / ps)), wz0 = int(Math::floor(world.position.z / ps));
		const int wx1 = int(Math::floor((world.position.x + world.size.x) / ps)), wz1 = int(Math::floor((world.position.z + world.size.z) / ps));
		for (int z = MAX(pz0, wz0); z <= MIN(pz1, wz1); z++) {
			for (int x = MAX(px0, wx0); x <= MIN(px1, wx1); x++) {
				const Rect2 r(x * ps, z * ps, ps, ps);
				float lo, hi;
				_height_range(r, lo, hi);
				const double nx = CLAMP(double(cam.x), double(r.position.x), double(r.position.x + ps)) - cam.x;
				const double nz = CLAMP(double(cam.z), double(r.position.y), double(r.position.y + ps)) - cam.z;
				const double fx = MAX(Math::abs(cam.x - r.position.x), Math::abs(cam.x - (r.position.x + ps)));
				const double fz = MAX(Math::abs(cam.z - r.position.y), Math::abs(cam.z - (r.position.y + ps)));
				const double ny = cam.y > hi ? cam.y - hi : (cam.y < lo ? lo - cam.y : 0.0);
				const double fy = MAX(Math::abs(cam.y - lo), Math::abs(cam.y - hi));
				const double dn = Math::sqrt(nx * nx + nz * nz + ny * ny);
				const double df = Math::sqrt(fx * fx + fz * fz + fy * fy);
				const AABB box(Vector3(r.position.x, lo - 2.0, r.position.y), Vector3(ps, hi - lo + 4.0, ps));
				bool in_view = true;
				for (const Plane &pl : planes) {
					// The box's corner farthest along the plane's normal (planes face out).
					const Vector3 c(pl.normal.x < 0.0 ? box.position.x + box.size.x : box.position.x, pl.normal.y < 0.0 ? box.position.y + box.size.y : box.position.y, pl.normal.z < 0.0 ? box.position.z + box.size.z : box.position.z);
					if (pl.distance_to(c) > 0.0) {
						in_view = false;
						break;
					}
				}
				const double s = in_view ? 1.0 : 4.0;
				const float mt = _max_tan(r);
				const double c = mt < 0.0f ? 1.0 : MAX(1.0 / Math::sqrt(1.0 + double(mt) * double(mt)), c_floor);
				const double lo_d = 0.5 * t / (pix * s);
				const double hi_d = 2.0 * t / (pix * s * c);
				if (df < lo_d || dn >= hi_d) {
					continue;
				}
				// Coarse levels first, then in view, then near.
				want(_key(l, Vector2i(x, z)), float((levels - l) * -1e6 + (in_view ? 0.0 : 5e5) + dn / ps));
			}
		}
	}

	wanted_last_frame = int(wants.size());
	// Wanted pages already held stay; the rest queue for a bake.
	LocalVector<Vector2> missing;
	for (uint32_t i = 0; i < wants.size(); i++) {
		const uint64_t k = want_keys[uint32_t(wants[i].y)];
		const int *s = resident.getptr(k);
		if (s) {
			slots[*s].used = frame;
			if (!slots[*s].baked) {
				missing.push_back(wants[i]);
			} else if (slots[*s].stale) {
				// After every page that is missing, coarse to fine as the rest: the old page reads meanwhile.
				missing.push_back(Vector2(wants[i].x + 1e8f, wants[i].y));
			}
		} else {
			missing.push_back(wants[i]);
		}
	}
	SortArray<Vector2, WantSort> sorter;
	sorter.sort(missing.ptr(), missing.size());

	PackedInt32Array bakes;
	PackedFloat64Array rects;
	const int budget = ready ? bake_budget : MAX(bake_budget, int(missing.size()));
	int baked = 0;
	for (uint32_t i = 0; i < missing.size() && baked < budget; i++) {
		const uint64_t k = want_keys[uint32_t(missing[i].y)];
		const int l = _key_level(k);
		const Vector2i p = _key_page(k);
		int slot = -1;
		if (const int *s = resident.getptr(k)) {
			slot = *s; // held but stale: baked again in place
		} else if (!free_slots.is_empty()) {
			slot = free_slots[free_slots.size() - 1];
			free_slots.resize(free_slots.size() - 1);
		} else {
			// The least recently wanted page not wanted now (never the coarsest level's).
			uint64_t oldest = frame;
			for (uint32_t j = 0; j < slots.size(); j++) {
				if (slots[j].used < oldest && slots[j].key != UINT64_MAX && _key_level(slots[j].key) != base) {
					oldest = slots[j].used;
					slot = int(j);
				}
			}
			if (slot < 0) {
				break; // the atlas holds only wanted pages: the rest wait, read from coarser levels
			}
			const int ol = _key_level(slots[slot].key);
			resident.erase(slots[slot].key);
			level_dirty[ol] = true;
		}
		slots[slot].key = k;
		slots[slot].used = frame;
		slots[slot].baked = true; // in this frame's bakes, before anything draws
		slots[slot].stale = false;
		resident[k] = slot;
		level_dirty[l] = true;
		const double t = _texel(l);
		const double ps = _page_size(l);
		float lo, hi;
		_height_range(Rect2(p.x * ps, p.y * ps, ps, ps), lo, hi);
		bakes.push_back(l);
		bakes.push_back(slot);
		rects.push_back(p.x * ps - BORDER * t);
		rects.push_back(p.y * ps - BORDER * t);
		rects.push_back(SLOT * t);
		rects.push_back(lo - 4.0);
		rects.push_back(hi + 4.0);
		baked++;
	}
	baked_last_frame = baked;
	baked_total += baked;

	if (!ready) {
		ready = true;
		const double ps = _page_size(base);
		const int x0 = int(Math::floor(world.position.x / ps)), z0 = int(Math::floor(world.position.z / ps));
		const int x1 = int(Math::floor((world.position.x + world.size.x) / ps)), z1 = int(Math::floor((world.position.z + world.size.z) / ps));
		for (int z = z0; z <= z1 && ready; z++) {
			for (int x = x0; x <= x1; x++) {
				const int *s = resident.getptr(_key(base, Vector2i(x, z)));
				if (!s || !slots[*s].baked) {
					ready = false;
					break;
				}
			}
		}
	}

	// Indirection of the levels whose window moved or whose pages changed.
	int dirty_mask = 0;
	PackedByteArray indirection;
	for (int l = 0; l < levels; l++) {
		if (level_dirty[l]) {
			dirty_mask |= 1 << l;
		}
	}
	if (dirty_mask) {
		// Every level's window, one under the other (64 x 64 x MAX_LEVELS rows): the path tracer's bindless textures
		// are 2D only, so the levels are not an array texture.
		indirection.resize(MAX_LEVELS * WINDOW * WINDOW * 4);
		memset(indirection.ptrw(), 0, indirection.size());
		uint8_t *w = indirection.ptrw();
		for (const KeyValue<uint64_t, int> &kv : resident) {
			const int l = _key_level(kv.key);
			if (!slots[kv.value].baked) {
				continue;
			}
			const Vector2i p = _key_page(kv.key) - origin[l];
			if (p.x < 0 || p.y < 0 || p.x >= WINDOW || p.y >= WINDOW) {
				continue;
			}
			uint8_t *e = w + ((size_t(l) * WINDOW + p.y) * WINDOW + p.x) * 4;
			e[0] = uint8_t(kv.value % atlas_pages);
			e[1] = uint8_t(kv.value / atlas_pages);
			e[2] = 255;
			e[3] = 255;
		}
		for (int l = 0; l < levels; l++) {
			level_dirty[l] = false;
		}
	}
	PackedFloat32Array level_data;
	if (levels_dirty) {
		level_data.resize(MAX_LEVELS * 4);
		float *d = level_data.ptrw();
		for (int l = 0; l < MAX_LEVELS; l++) {
			const double ps = l < levels ? _page_size(l) : 1.0;
			d[l * 4 + 0] = float(origin[l].x * ps);
			d[l * 4 + 1] = float(origin[l].y * ps);
			d[l * 4 + 2] = float(ps);
			d[l * 4 + 3] = l < levels ? 1.0f : 0.0f;
		}
		levels_dirty = false;
	}

	const Vector4 params2(anisotropy, max_slope_cos, 0.0, 0.0);
	if (!bakes.is_empty() || dirty_mask || !level_data.is_empty() || !rd_created || params2 != published_params2 || ready != published_ready) {
		published_params2 = params2;
		published_ready = ready;
		RS::get_singleton()->call_on_render_thread(callable_mp(this, &TerrainVirtualTexture::_render_frame).bind(bakes, rects, indirection, dirty_mask, level_data, p_scenario, p_material, atlas_pages, ready, params2));
	}
}

void TerrainVirtualTexture::_render_frame(const PackedInt32Array &p_bakes, const PackedFloat64Array &p_bake_rects, const PackedByteArray &p_indirection, int p_dirty_levels, const PackedFloat32Array &p_levels, RID p_scenario, RID p_material, int p_atlas_pages, bool p_ready, const Vector4 &p_params2) {
	RenderingDevice *rd = RenderingDevice::get_singleton();
	RenderingServer *rs = RenderingServer::get_singleton();
	ERR_FAIL_NULL(rd);
	const int atlas_px = p_atlas_pages * SLOT;
	if (!rd_created) {
		RD::TextureFormat tf;
		tf.texture_type = RD::TEXTURE_TYPE_2D;
		tf.format = RD::DATA_FORMAT_R8G8B8A8_UNORM;
		tf.width = SLOT;
		tf.height = SLOT;
		tf.usage_bits = RD::TEXTURE_USAGE_COLOR_ATTACHMENT_BIT | RD::TEXTURE_USAGE_CAN_COPY_FROM_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT;
		for (int i = 0; i < LAYERS; i++) {
			rd_scratch[i] = rd->texture_create(tf, RD::TextureView());
		}
		tf.format = RD::DATA_FORMAT_R32_SFLOAT;
		rd_scratch_depth = rd->texture_create(tf, RD::TextureView());
		tf.format = rd->texture_is_format_supported_for_usage(RD::DATA_FORMAT_D32_SFLOAT, RD::TEXTURE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT) ? RD::DATA_FORMAT_D32_SFLOAT : RD::DATA_FORMAT_X8_D24_UNORM_PACK32;
		tf.usage_bits = RD::TEXTURE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
		rd_depth = rd->texture_create(tf, RD::TextureView());

		// The atlases: compressed (BC3 albedo and roughness, BC5 pairs; Far Cry 4 and Call of Duty compress their
		// pages on the GPU as they bake them), or the bake's four RGBA8 layers as they are.
		rd_compressed = compress && rd->texture_is_format_supported_for_usage(RD::DATA_FORMAT_BC5_UNORM_BLOCK, RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_CAN_COPY_TO_BIT) && rd->texture_is_format_supported_for_usage(RD::DATA_FORMAT_BC3_UNORM_BLOCK, RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_CAN_COPY_TO_BIT) && _bc_init(rd);
		tf.width = atlas_px;
		tf.height = atlas_px;
		tf.usage_bits = RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_CAN_COPY_TO_BIT;
		for (int i = 0; i < (rd_compressed ? ATLASES : LAYERS); i++) {
			tf.format = rd_compressed ? (i == 0 ? RD::DATA_FORMAT_BC3_UNORM_BLOCK : RD::DATA_FORMAT_BC5_UNORM_BLOCK) : RD::DATA_FORMAT_R8G8B8A8_UNORM;
			rd_atlas[i] = rd->texture_create(tf, RD::TextureView());
			rd->set_resource_name(rd_atlas[i], "Terrain VT atlas " + itos(i));
		}
		Vector<RID> fb;
		for (int i = 0; i < LAYERS; i++) {
			fb.push_back(rd_scratch[i]);
		}
		fb.push_back(rd_scratch_depth);
		fb.push_back(rd_depth);
		rd_fb = rd->framebuffer_create(fb);

		tf.texture_type = RD::TEXTURE_TYPE_2D;
		tf.format = RD::DATA_FORMAT_R8G8B8A8_UNORM;
		tf.width = WINDOW;
		tf.height = WINDOW * MAX_LEVELS;
		tf.array_layers = 1;
		tf.usage_bits = RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_CAN_UPDATE_BIT | RD::TEXTURE_USAGE_CAN_COPY_TO_BIT;
		rd_indirection = rd->texture_create(tf, RD::TextureView());
		rd->texture_clear(rd_indirection, Color(0, 0, 0, 0), 0, 1, 0, 1);
		tf.format = RD::DATA_FORMAT_R32G32B32A32_SFLOAT;
		tf.width = MAX_LEVELS;
		tf.height = 1;
		tf.array_layers = 1;
		rd_levels = rd->texture_create(tf, RD::TextureView());
		rd->texture_clear(rd_levels, Color(0, 0, 0, 0), 0, 1, 0, 1);

		// The shader reads six: uncompressed, the pairs come from the bake's layers (1 and 2 from layer 1, 3 and 4
		// from layer 2, 5 from layer 3; terrain_vt_params2.z 0 tells it to take the second of each from .ba).
		static const int uncompressed_layer[ATLASES] = { 0, 1, 1, 2, 2, 3 };
		for (int i = 0; i < (rd_compressed ? ATLASES : LAYERS); i++) {
			tex_atlas[i] = rs->texture_rd_create(rd_atlas[i]);
		}
		for (int i = 0; i < ATLASES; i++) {
			rs->global_shader_parameter_set(StringName("terrain_vt_atlas" + itos(i)), tex_atlas[rd_compressed ? i : uncompressed_layer[i]]);
		}
		tex_indirection = rs->texture_rd_create(rd_indirection);
		tex_levels = rs->texture_rd_create(rd_levels);
		rs->global_shader_parameter_set("terrain_vt_indirection", tex_indirection);
		rs->global_shader_parameter_set("terrain_vt_levels", tex_levels);
		rd_created = true;
	}

	// Each page: the material's bake pass from straight above into the scratch target, then into its slot.
	const int count = p_bakes.size() / 2;
	for (int j = 0; j < count; j++) {
		const int slot = p_bakes[j * 2 + 1];
		const double x0 = p_bake_rects[j * 5 + 0];
		const double z0 = p_bake_rects[j * 5 + 1];
		const double size = p_bake_rects[j * 5 + 2];
		const double lo = p_bake_rects[j * 5 + 3];
		const double hi = p_bake_rects[j * 5 + 4];
		Transform3D cam;
		// Looking down -Y, screen right +X, screen up -Z. Read back, a page's v runs toward -Z (checked by a bake that
		// wrote its world position): the shader flips v.
		cam.basis = Basis(Vector3(1, 0, 0), Vector3(0, 0, -1), Vector3(0, 1, 0));
		cam.origin = Vector3(x0 + size * 0.5, hi + 1.0, z0 + size * 0.5);
		Projection proj;
		const real_t half = size * 0.5;
		proj.set_orthogonal(-half, half, -half, half, 0.5, (hi - lo) + 2.0);
		const AABB cull(Vector3(x0, lo, z0), Vector3(size, hi - lo, size));
		rs->scenario_bake_material(p_scenario, p_material, cull, cam, proj, rd_fb, Rect2i(0, 0, SLOT, SLOT));
		const Vector3 to((slot % p_atlas_pages) * SLOT, (slot / p_atlas_pages) * SLOT, 0);
		if (rd_compressed) {
			_bc_page(rd, to);
		} else {
			for (int i = 0; i < LAYERS; i++) {
				rd->texture_copy(rd_scratch[i], rd_atlas[i], Vector3(), to, Vector3(SLOT, SLOT, 1), 0, 0, 0, 0);
			}
		}
	}

	if (p_dirty_levels && !p_indirection.is_empty()) {
		rd->texture_update(rd_indirection, 0, p_indirection);
	}
	if (!p_levels.is_empty()) {
		rd->texture_update(rd_levels, 0, p_levels.to_byte_array());
	}
	rs->global_shader_parameter_set("terrain_vt_params", Vector4(float(LEVEL0_TEXEL), float(levels), float(atlas_px), p_ready ? 1.0f : 0.0f));
	rs->global_shader_parameter_set("terrain_vt_params2", Vector4(p_params2.x, p_params2.y, rd_compressed ? 1.0f : 0.0f, 0.0f));
}

// What each compressed atlas holds, from the bake's layers (0: sqrt albedo, roughness; 1: normal x, z, porosity,
// baked; 2: rock, scree, sand, bare; 3: gully, till): atlas 0 is BC3 of layer 0, the others BC5 of two channels.
static const int BC_TABLE[TerrainVirtualTexture::ATLASES][3] = {
	{ 0, 0, 3 }, // BC3: colour (BC1) of layer 0, alpha (BC4) its channel 3
	{ 1, 0, 1 }, // BC5: layer, first channel, second channel
	{ 1, 2, 3 },
	{ 2, 0, 1 },
	{ 2, 2, 3 },
	{ 3, 0, 1 },
};

bool TerrainVirtualTexture::_bc_init(RenderingDevice *p_rd) {
	const char *sources[3] = { bc1_shader_glsl, bc4_shader_glsl, alpha_stitch_shader_glsl };
	const char *versions[3] = { "standard", "unsigned", "" };
	for (int i = 0; i < 3; i++) {
		Ref<RDShaderFile> file;
		file.instantiate();
		if (file->parse_versions_from_text(sources[i]) != OK) {
			file->print_errors("Terrain virtual texture: block compression shader");
			_bc_free(p_rd);
			return false;
		}
		bc_shader[i] = p_rd->shader_create_from_spirv(file->get_spirv_stages(versions[i]));
		if (bc_shader[i].is_null()) {
			_bc_free(p_rd);
			return false;
		}
		bc_pipeline[i] = p_rd->compute_pipeline_create(bc_shader[i]);
	}
	LocalVector<float> table;
	table.resize(256 * 4);
	for (int i = 0; i < 256; i++) {
		table[i * 2 + 0] = float(stb__OMatch5[i][0]);
		table[i * 2 + 1] = float(stb__OMatch5[i][1]);
		table[512 + i * 2 + 0] = float(stb__OMatch6[i][0]);
		table[512 + i * 2 + 1] = float(stb__OMatch6[i][1]);
	}
	bc_table = p_rd->storage_buffer_create(table.size() * sizeof(float), Span<float>(table).reinterpret<uint8_t>());
	RD::SamplerState ss;
	ss.mag_filter = RD::SAMPLER_FILTER_NEAREST;
	ss.min_filter = RD::SAMPLER_FILTER_NEAREST;
	ss.repeat_u = RD::SAMPLER_REPEAT_MODE_CLAMP_TO_EDGE;
	ss.repeat_v = RD::SAMPLER_REPEAT_MODE_CLAMP_TO_EDGE;
	bc_sampler = p_rd->sampler_create(ss);
	RD::TextureFormat tf;
	tf.texture_type = RD::TEXTURE_TYPE_2D;
	tf.width = SLOT_BLOCKS;
	tf.height = SLOT_BLOCKS;
	tf.format = RD::DATA_FORMAT_R32G32_UINT;
	tf.usage_bits = RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT;
	for (int i = 0; i < 2; i++) {
		bc_tmp[i] = p_rd->texture_create(tf, RD::TextureView());
	}
	tf.format = RD::DATA_FORMAT_R32G32B32A32_UINT;
	tf.usage_bits = RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_CAN_COPY_FROM_BIT;
	bc_out = p_rd->texture_create(tf, RD::TextureView());

	auto sampled = [&](int p_binding, RID p_texture) {
		RD::Uniform u;
		u.uniform_type = RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE;
		u.binding = p_binding;
		u.append_id(bc_sampler);
		u.append_id(p_texture);
		return u;
	};
	auto image = [&](int p_binding, RID p_texture) {
		RD::Uniform u;
		u.uniform_type = RD::UNIFORM_TYPE_IMAGE;
		u.binding = p_binding;
		u.append_id(p_texture);
		return u;
	};
	{
		RD::Uniform table_u;
		table_u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		table_u.binding = 2;
		table_u.append_id(bc_table);
		bc_set_bc1 = p_rd->uniform_set_create(Vector<RD::Uniform>{ sampled(0, rd_scratch[0]), image(1, bc_tmp[0]), table_u }, bc_shader[0], 0);
	}
	for (int i = 0; i < LAYERS; i++) {
		for (int j = 0; j < 2; j++) {
			bc_set_bc4[i][j] = p_rd->uniform_set_create(Vector<RD::Uniform>{ sampled(0, rd_scratch[i]), image(1, bc_tmp[j]) }, bc_shader[1], 0);
		}
	}
	// The stitch writes its first input's 8 bytes first: BC3 is the alpha block then the colour's; BC5 red then green.
	bc_set_stitch[0] = p_rd->uniform_set_create(Vector<RD::Uniform>{ sampled(0, bc_tmp[0]), sampled(1, bc_tmp[1]), image(2, bc_out) }, bc_shader[2], 0);
	bc_set_stitch[1] = p_rd->uniform_set_create(Vector<RD::Uniform>{ sampled(0, bc_tmp[1]), sampled(1, bc_tmp[0]), image(2, bc_out) }, bc_shader[2], 0);
	return true;
}

void TerrainVirtualTexture::_bc_page(RenderingDevice *p_rd, const Vector3 &p_to) {
	struct Push {
		uint32_t value;
		uint32_t padding[3];
	};
	const int groups8 = (SLOT_BLOCKS + 7) / 8;
	const int groups4 = (SLOT_BLOCKS + 3) / 4;
	auto bc4 = [&](int p_layer, int p_channel, int p_tmp) {
		RD::ComputeListID cl = p_rd->compute_list_begin();
		p_rd->compute_list_bind_compute_pipeline(cl, bc_pipeline[1]);
		p_rd->compute_list_bind_uniform_set(cl, bc_set_bc4[p_layer][p_tmp], 0);
		const Push push = { uint32_t(p_channel), { 0, 0, 0 } };
		p_rd->compute_list_set_push_constant(cl, &push, sizeof(Push));
		p_rd->compute_list_dispatch(cl, 1, groups4, groups4);
		p_rd->compute_list_end();
	};
	for (int a = 0; a < ATLASES; a++) {
		const int layer = BC_TABLE[a][0];
		int first = 0; // the tmp whose block goes first
		if (a == 0) {
			// BC1 colour into tmp 0, BC4 alpha into tmp 1; BC3 puts the alpha block first.
			RD::ComputeListID cl = p_rd->compute_list_begin();
			p_rd->compute_list_bind_compute_pipeline(cl, bc_pipeline[0]);
			p_rd->compute_list_bind_uniform_set(cl, bc_set_bc1, 0);
			const Push push = { 2, { 0, 0, 0 } }; // refinement passes, as the importer
			p_rd->compute_list_set_push_constant(cl, &push, sizeof(Push));
			p_rd->compute_list_dispatch(cl, groups8, groups8, 1);
			p_rd->compute_list_end();
			bc4(layer, BC_TABLE[a][2], 1);
			first = 1;
		} else {
			bc4(layer, BC_TABLE[a][1], 0);
			bc4(layer, BC_TABLE[a][2], 1);
		}
		RD::ComputeListID cl = p_rd->compute_list_begin();
		p_rd->compute_list_bind_compute_pipeline(cl, bc_pipeline[2]);
		p_rd->compute_list_bind_uniform_set(cl, bc_set_stitch[first], 0);
		p_rd->compute_list_dispatch(cl, groups8, groups8, 1);
		p_rd->compute_list_end();
		// A block per texel in, 4 x 4 texels per block out (a size-compatible copy).
		p_rd->texture_copy(bc_out, rd_atlas[a], Vector3(), p_to, Vector3(SLOT_BLOCKS, SLOT_BLOCKS, 1), 0, 0, 0, 0);
	}
}

void TerrainVirtualTexture::_bc_free(RenderingDevice *p_rd) {
	// Uniform sets go with the resources they bind.
	for (int i = 0; i < 2; i++) {
		if (bc_tmp[i].is_valid()) {
			p_rd->free_rid(bc_tmp[i]);
		}
		bc_tmp[i] = RID();
	}
	// The pipelines go with their shaders.
	RID *rids[] = { &bc_out, &bc_table, &bc_sampler, &bc_shader[0], &bc_shader[1], &bc_shader[2] };
	for (RID *r : rids) {
		if (r->is_valid()) {
			p_rd->free_rid(*r);
		}
		*r = RID();
	}
	for (int i = 0; i < 3; i++) {
		bc_pipeline[i] = RID();
	}
	bc_set_bc1 = RID();
	for (int i = 0; i < LAYERS; i++) {
		bc_set_bc4[i][0] = bc_set_bc4[i][1] = RID();
	}
	bc_set_stitch[0] = bc_set_stitch[1] = RID();
}

void TerrainVirtualTexture::invalidate(const Rect2 &p_rect) {
	for (KeyValue<uint64_t, int> &kv : resident) {
		const int l = _key_level(kv.key);
		const double ps = _page_size(l);
		const double b = BORDER * _texel(l);
		const Vector2i p = _key_page(kv.key);
		const Rect2 r(p.x * ps - b, p.y * ps - b, ps + 2.0 * b, ps + 2.0 * b);
		if (r.intersects(p_rect)) {
			slots[kv.value].baked = false;
			level_dirty[l] = true;
		}
	}
}

void TerrainVirtualTexture::invalidate_all() {
	// A change everywhere (the material's layers, scans, season): the pages are rebaked within the budget, after the
	// missing ones, and read as they were until then. A whole-world drop would send every pixel back to the
	// per-pixel blend at once.
	for (KeyValue<uint64_t, int> &kv : resident) {
		slots[kv.value].stale = true;
	}
}

void TerrainVirtualTexture::_render_free() {
	RenderingDevice *rd = RenderingDevice::get_singleton();
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rd_created || !rd || !rs) {
		return;
	}
	rs->global_shader_parameter_set("terrain_vt_params", Vector4());
	// The globals let go of the textures before they are freed (the shader then binds its defaults).
	for (int i = 0; i < ATLASES; i++) {
		rs->global_shader_parameter_set(StringName("terrain_vt_atlas" + itos(i)), RID());
	}
	rs->global_shader_parameter_set("terrain_vt_indirection", RID());
	rs->global_shader_parameter_set("terrain_vt_levels", RID());
	// The framebuffer first: freeing its attachments frees it with them.
	if (rd_fb.is_valid() && rd->framebuffer_is_valid(rd_fb)) {
		rd->free_rid(rd_fb);
	}
	_bc_free(rd);
	for (int i = 0; i < ATLASES; i++) {
		if (tex_atlas[i].is_valid()) {
			rs->free_rid(tex_atlas[i]);
		}
		if (rd_atlas[i].is_valid()) {
			rd->free_rid(rd_atlas[i]);
		}
		tex_atlas[i] = RID();
		rd_atlas[i] = RID();
	}
	for (int i = 0; i < LAYERS; i++) {
		rd->free_rid(rd_scratch[i]);
		rd_scratch[i] = RID();
	}
	rs->free_rid(tex_indirection);
	rs->free_rid(tex_levels);
	rd->free_rid(rd_scratch_depth);
	rd->free_rid(rd_depth);
	rd->free_rid(rd_indirection);
	rd->free_rid(rd_levels);
	tex_indirection = tex_levels = RID();
	rd_fb = rd_scratch_depth = rd_depth = rd_indirection = rd_levels = RID();
	rd_created = false;
}

void TerrainVirtualTexture::clear() {
	slots.clear();
	free_slots.clear();
	resident.clear();
	world = AABB();
	ready = false;
	published_ready = false;
	published_params2 = Vector4();
	if (RenderingServer::get_singleton()) {
		RenderingServer::get_singleton()->call_on_render_thread(callable_mp(this, &TerrainVirtualTexture::_render_free));
	}
}

void TerrainVirtualTexture::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_resident_count"), &TerrainVirtualTexture::get_resident_count);
	ClassDB::bind_method(D_METHOD("get_level_count"), &TerrainVirtualTexture::get_level_count);
	ClassDB::bind_method(D_METHOD("is_ready"), &TerrainVirtualTexture::is_ready);
	ClassDB::bind_method(D_METHOD("get_baked_last_frame"), &TerrainVirtualTexture::get_baked_last_frame);
	ClassDB::bind_method(D_METHOD("get_wanted_count"), &TerrainVirtualTexture::get_wanted_count);
	ClassDB::bind_method(D_METHOD("invalidate", "rect"), &TerrainVirtualTexture::invalidate);
	ClassDB::bind_method(D_METHOD("invalidate_all"), &TerrainVirtualTexture::invalidate_all);
}

TerrainVirtualTexture::~TerrainVirtualTexture() {
	// The render thread still holds a call bound to this object only while a frame is queued; free in place.
	_render_free();
}
