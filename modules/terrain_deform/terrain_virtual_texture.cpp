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

#include "terrain_page_blocks.h"

#include "core/templates/fixed_vector.h"
#include "core/config/project_settings.h"
#include "core/io/image.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "core/templates/sort_array.h"
#include "servers/rendering/renderer_rd/page_feedback_rd.h"
#include "servers/rendering/rendering_device.h"
#include "servers/rendering/rendering_device_binds.h"
#include "servers/rendering/rendering_method.h"
#include "servers/rendering/rendering_perf_features.h"
#include "servers/rendering/rendering_server.h"
#include "servers/rendering/rendering_server_globals.h"

// Betsy's block compressors (Godot's texture importer), built into this module where the importer is not.
#include "modules/betsy/alpha_stitch.glsl.gen.h"
#include "modules/betsy/bc1.glsl.gen.h"
#include "modules/betsy/bc4.glsl.gen.h"
#include "modules/betsy/betsy_bc1.h"

void TerrainVirtualTexture::set_compress(bool p_compress) {
	if (p_compress == compress) {
		return;
	}
	clear();
	compress = p_compress;
}

void TerrainVirtualTexture::set_atlas_pages(int p_pages) {
	p_pages = CLAMP(p_pages, 4, 16384 / SLOT); // the atlas within desktop GPUs' 16384-texel 2D limit
	if (p_pages == atlas_pages) {
		return;
	}
	clear();
	atlas_pages = p_pages;
}

void TerrainVirtualTexture::set_bake_budget(int p_pages, int p_steady) {
	bake_budget = MAX(p_pages, 1);
	steady_budget = p_steady > 0 ? MIN(p_steady, bake_budget) : bake_budget;
}

void TerrainVirtualTexture::set_side_pages(bool p_enabled) {
	if (side_pages != p_enabled) {
		side_pages = p_enabled;
		clear();
	}
}

Rect2 TerrainVirtualTexture::_page_plan(uint64_t p_key) {
	const int l = _key_level(p_key);
	const double ps = _page_size(l);
	const double b = BORDER * _texel(l);
	const int side = _key_side(p_key);
	if (side < 0) {
		const Vector2i p = _key_page(p_key);
		return Rect2(p.x * ps - b, p.y * ps - b, ps + 2.0 * b, ps + 2.0 * b);
	}
	// x sides: lateral along z, slab along x; z sides: lateral along x, slab along z.
	const Vector3i p = _key_side_page(p_key);
	const double lat = p.x * ps - b, slab = p.z * ps - b;
	return side < 2 ? Rect2(slab, lat, ps + 2.0 * b, ps + 2.0 * b) : Rect2(lat, slab, ps + 2.0 * b, ps + 2.0 * b);
}

void TerrainVirtualTexture::set_heights(const HeightGrid &p_heights) {
	ranges_changed(); // waits for the walk that reads them
	heights = p_heights;
	tan_pyramid.clear();
	tan_size.clear();
	side_pyramid.clear();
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
	const bool sides = heights.face.size() == heights.tan.size() && heights.sub_lo.size() == heights.tan.size() * SIDES && heights.sub_hi.size() == heights.tan.size() * SIDES;
	{
		LocalVector<SideCell> sb;
		if (sides) {
			sb.resize(heights.tan.size());
			for (uint32_t i = 0; i < sb.size(); i++) {
				sb[i].face = heights.face[i];
				for (int k = 0; k < SIDES; k++) {
					if (sb[i].face & (1 << k)) {
						sb[i].lo[k] = heights.sub_lo[k * sb.size() + i];
						sb[i].hi[k] = heights.sub_hi[k * sb.size() + i];
					}
				}
			}
		}
		side_pyramid.push_back(std::move(sb));
	}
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
		LocalVector<SideCell> sc;
		if (sides) {
			const LocalVector<SideCell> &sf = side_pyramid[side_pyramid.size() - 1];
			sc.resize(cs.x * cs.y);
			for (int z = 0; z < cs.y; z++) {
				for (int x = 0; x < cs.x; x++) {
					SideCell m;
					for (int k = 0; k < 4; k++) {
						const int fx = 2 * x + (k & 1), fz = 2 * z + (k >> 1);
						if (fx < fs.x && fz < fs.y) {
							const SideCell &f2 = sf[fz * fs.x + fx];
							m.face |= f2.face;
							for (int sd = 0; sd < SIDES; sd++) {
								m.lo[sd] = MIN(m.lo[sd], f2.lo[sd]);
								m.hi[sd] = MAX(m.hi[sd], f2.hi[sd]);
							}
						}
					}
					sc[z * cs.x + x] = m;
				}
			}
		}
		side_pyramid.push_back(std::move(sc));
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
	// A page finer than the slope cells: the heights under it (a near page by a cliff is not as near as the cliff's
	// whole range would put it).
	if (fine_range && heights.tan_width > 0 && p_rect.size.x < heights.rect.size.x / heights.tan_width) {
		uint8_t face;
		float lo, hi, slo[SIDES], shi[SIDES];
		fine_range(fine_userdata, p_rect, lo, hi, slo, shi, face);
		if (lo <= hi) {
			r_lo = lo;
			r_hi = hi;
		}
		return;
	}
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

// The height range and steep faces' sides under p_rect: from the heights themselves when the rect is finer than a
// cell (and Landscape3D gave them), else from the pyramid (the cells it touches, at most 4 x 4 reads).
void TerrainVirtualTexture::_side_range(const Rect2 &p_rect, float *r_lo, float *r_hi, uint8_t &r_face) const {
	for (int k = 0; k < SIDES; k++) {
		r_lo[k] = 1e30f;
		r_hi[k] = -1e30f;
	}
	r_face = 0;
	if (side_pyramid.is_empty() || side_pyramid[0].is_empty()) {
		return;
	}
	const Vector2 cell = heights.rect.size / Vector2(heights.tan_width, heights.tan_height);
	if (fine_range && p_rect.size.x < cell.x && p_rect.size.y < cell.y) {
		float lo, hi;
		fine_range(fine_userdata, p_rect, lo, hi, r_lo, r_hi, r_face);
		return;
	}
	const Vector2 a = (p_rect.position - heights.rect.position) / cell;
	const Vector2 b = (p_rect.get_end() - heights.rect.position) / cell;
	int k = 0;
	while (k + 1 < int(side_pyramid.size()) && ((int(Math::floor(b.x)) >> k) - (int(Math::floor(a.x)) >> k) > 3 || (int(Math::floor(b.y)) >> k) - (int(Math::floor(a.y)) >> k) > 3)) {
		k++;
	}
	const Vector2i sz = tan_size[k];
	if (Math::floor(b.x) < 0 || Math::floor(b.y) < 0 || (int(Math::floor(a.x)) >> k) >= sz.x || (int(Math::floor(a.y)) >> k) >= sz.y) {
		return;
	}
	const int x0 = CLAMP(int(Math::floor(a.x)) >> k, 0, sz.x - 1), x1 = CLAMP(int(Math::floor(b.x)) >> k, 0, sz.x - 1);
	const int z0 = CLAMP(int(Math::floor(a.y)) >> k, 0, sz.y - 1), z1 = CLAMP(int(Math::floor(b.y)) >> k, 0, sz.y - 1);
	for (int z = z0; z <= z1; z++) {
		for (int x = x0; x <= x1; x++) {
			const SideCell &c = side_pyramid[k][z * sz.x + x];
			r_face |= c.face;
			for (int sd = 0; sd < SIDES; sd++) {
				r_lo[sd] = MIN(r_lo[sd], c.lo[sd]);
				r_hi[sd] = MAX(r_hi[sd], c.hi[sd]);
			}
		}
	}
}

TerrainVirtualTexture::PageRange &TerrainVirtualTexture::_page_range(int p_level, const Vector2i &p_page) {
	LocalVector<PageRange> &ranges = page_ranges[p_level];
	if (ranges.is_empty()) {
		ranges.resize(WINDOW * WINDOW);
	}
	PageRange &r = ranges[(p_page.y & (WINDOW - 1)) * WINDOW + (p_page.x & (WINDOW - 1))];
	if (r.page != p_page) {
		r.page = p_page;
		r.top = 0;
		r.side = 0;
	}
	return r;
}

const TerrainVirtualTexture::PageRange &TerrainVirtualTexture::_page_range_top(int p_level, const Vector2i &p_page) {
	PageRange &r = _page_range(p_level, p_page);
	if (r.top != range_serial) {
		const double ps = _page_size(p_level);
		const Rect2 rect(p_page.x * ps, p_page.y * ps, ps, ps);
		_height_range(rect, r.lo, r.hi);
		r.tan = _max_tan(rect);
		r.top = range_serial;
	}
	return r;
}

const TerrainVirtualTexture::PageRange &TerrainVirtualTexture::_page_range_side(int p_level, const Vector2i &p_page) {
	PageRange &r = _page_range(p_level, p_page);
	if (r.side != range_serial) {
		const double ps = _page_size(p_level);
		_side_range(Rect2(p_page.x * ps, p_page.y * ps, ps, ps), r.side_lo, r.side_hi, r.face);
		r.side = range_serial;
	}
	return r;
}

// The latest readback's requests, counted by _walk_run(): decoded here (the shader's tm_vt_key: the 64-bit page key with
// level + 1 in its top 4 bits, 0 no request) and kept while asked for within the last FEEDBACK_KEEP frames: each readback
// samples one pixel in 64, so a page seen by a few cells may miss a readback or two.
void TerrainVirtualTexture::_feedback_take(int p_base) {
	const uint64_t frame_due = asks_frame;
	// Mobile: a readback covers each draw once in this many frames, with a pixel of each 4 x 4.
	const uint64_t turns = asks_turns;
	const uint64_t cell_pixels = turns > 1 ? FEEDBACK_CELL_PIXELS / 4 : FEEDBACK_CELL_PIXELS;
	feedback_hit_pixels = (1.0f - FEEDBACK_FADE) * float(cell_pixels);
	ground_reports_due.clear();
	if (!requests.is_empty()) {
		LocalVector<RequestCount> hits;
		int cells = 0;
		int cells_held = 0;
		int cells_next = 0;
		int ground_cells = 0;
		int ground_served = 0;
		int raster_cells = 0;
		int raster_pages = 0;
		for (const RequestCount &r : requests) {
			const uint64_t v = r.request;
			const int l1 = int(v >> 60);
			if (l1 >= 14) {
				// Which shader the ground there needs (tm_vt_report), and which one drew it.
				ground_needs[report_path_traced(v)][report_need(v)] += r.cells;
				ground_cells += r.cells;
				ground_served += report_need(v) == 0 ? r.cells : 0;
				if (!report_path_traced(v)) {
					raster_cells += r.cells;
					raster_pages += l1 == 14 && report_need(v) != 2 ? r.cells : 0;
					ground_drawn.by[l1 == 15 ? GroundDrawn::FULL : (report_need(v) == 2 ? GroundDrawn::NO_PAGE : GroundDrawn::PAGE)] += r.cells;
					ground_drawn.need[report_need(v)] += r.cells;
				} else {
					const bool patch = report_patch(v);
					const bool by_short = report_short(v);
					const int need = report_need(v);
					ground_hits[patch][l1 == 15 ? (need == 0 ? HIT_PAGE : (by_short ? HIT_SHORT_COARSER : HIT_MIXED)) : (need == 0 ? HIT_LAYERED : (need == 2 ? HIT_NO_PAGE : HIT_COARSER))] += r.cells;
					ground_reports_due.push_back({ v ^ (uint64_t(patch) << 26) ^ (uint64_t(by_short) << 54), r.cells });
					continue;
				}
				ground_reports_due.push_back(r);
				continue;
			}
			if (l1 < 1 || l1 > p_base) {
				continue; // not ours, torn or the coarsest level (always resident)
			}
			const uint64_t k = v - (uint64_t(1) << 60);
			const int side = _key_side(k);
			if (side >= SIDES || (side >= 0 && !side_pages)) {
				continue;
			}
			if (side < 0) {
				// From above, a page outside its level's window has no indirection entry.
				const Vector2i p = _key_page(k) - origin[l1 - 1];
				if (p.x < 0 || p.y < 0 || p.x >= WINDOW || p.y >= WINDOW) {
					continue;
				}
			}
			cells += r.cells;
			hits.push_back({ k, r.cells });
			const int *slot = resident.getptr(k);
			if (slot && slots[*slot].baked) {
				cells_held += r.cells;
			} else if (next_coarser()) {
				// The coarsest level holds the whole world from above.
				const uint64_t coarser = _next_coarser_key(k, p_base);
				const int *next = resident.getptr(coarser);
				cells_next += (coarser == UINT64_MAX ? side < 0 : next && slots[*next].baked) ? r.cells : 0;
			}
		}
		if (ground_cells > 0) {
			perf_feature_set(PERF_GROUND_SERVED_PERCENT, 100 * ground_served / ground_cells);
		}
		if (raster_cells > 0) {
			perf_feature_set(PERF_GROUND_PAGES_PERCENT, 100 * raster_pages / raster_cells);
		}
		if (cells > 0) {
			perf_feature_set(PERF_GROUND_PAGES_HELD_PERCENT, 100 * cells_held / cells);
			perf_feature_set(PERF_GROUND_PAGES_COARSER_PERCENT, 100 * cells_next / cells);
		}
		requests.clear();
		// A frame of ground reports alone (every other one) asked for no page: it neither fades the counts nor empties
		// the share.
		if (cells > 0) {
			for (KeyValue<uint64_t, FeedbackEntry> &kv : feedback_keys) {
				// A readback samples one pixel in 64, so a page a few of them see counts anything from none to a handful.
				// Averaged over some ten readbacks the counts hold still; over four, about three pages a readback traded
				// places in a full pool, a bake each, with the camera still. Not seen for five: out of view, its place is
				// free for what came in.
				kv.value.hits *= frame_due - kv.value.seen > (turns > 1 ? 5 * turns : 10) ? 0.5f : FEEDBACK_FADE;
			}
		}
		for (const RequestCount &r : hits) {
			FeedbackEntry &e = feedback_keys[r.request];
			e.hits += float(r.cells);
			e.seen = frame_due;
		}
		if (cells > 0) {
			// What the pages not held cost since the readback before this one.
			const uint64_t frames = CLAMP(frame_due - feedback_data_frame, turns, 4 * turns);
			// Less what the page that would make room served meanwhile: a page worth no more than that one never pays, so two
			// of a kind do not trade places for ever. Counted from nothing again each time it runs out (Page's cumulative
			// sum test, 1954), so a page the view closes in on carries no old debt.
			const uint64_t served = uint64_t(place_worth * float(frames));
			if (served > 0) {
				for (KeyValue<uint64_t, MissedEntry> &kv : missed) {
					if (kv.value.texels > served) {
						kv.value.texels -= served;
					} else {
						kv.value.texels = 0;
						kv.value.since = frame_due - MIN(frames, frame_due);
					}
				}
			}
			const bool next = next_coarser();
			for (const RequestCount &r : hits) {
				const uint64_t pixels = uint64_t(r.cells) * cell_pixels * frames;
				_missed_add(r.request, pixels, frames);
				const uint64_t parent = next ? _next_coarser_key(r.request, p_base) : UINT64_MAX;
				if (parent != UINT64_MAX && !resident.has(r.request)) {
					_missed_add(parent, pixels * BLEND_PIXEL_TEXELS, frames);
				}
				if (relief && _key_side(r.request) < 0) {
					Vector2i p = _key_page(r.request);
					for (int l = _key_level(r.request) + 1; l < MIN(_key_level(r.request) + 1 + RELIEF_PARENTS, p_base); l++) {
						p = Vector2i(p.x >> 1, p.y >> 1);
						_missed_add(_key(l, p), pixels, frames);
					}
				}
			}
		}
		if (cells > 0) {
			feedback_cells = cells;
			feedback_cells_held = cells_held;
			feedback_cells_next = cells_next;
			feedback_data_frame = frame_due;
		}
	}
	LocalVector<uint64_t> gone;
	for (const KeyValue<uint64_t, FeedbackEntry> &kv : feedback_keys) {
		if (frame_due - kv.value.seen > FEEDBACK_KEEP) {
			gone.push_back(kv.key);
		}
	}
	for (uint64_t k : gone) {
		feedback_keys.erase(k);
	}
	gone.clear();
	for (const KeyValue<uint64_t, MissedEntry> &kv : missed) {
		if (resident.has(kv.key) || frame_due - kv.value.seen > FEEDBACK_KEEP) {
			gone.push_back(kv.key);
		}
	}
	for (uint64_t k : gone) {
		missed.erase(k);
	}
	// No terrain requests lately (the path tracer draws no colour pass, or no ground in view): the distance rule.
	feedback_active = feedback_data_frame > 0 && frame_due - feedback_data_frame <= FEEDBACK_KEEP && !feedback_keys.is_empty();
}

// Whether this frame bakes up to bake_budget pages rather than steady_budget: for BURST_FRAMES after a readback in which
// more than BURST_SHARE of the asking pixels found neither their page nor the next coarser one (a cut, a fast turn, the
// first frames), so the picture sharpens as fast as it ever did. A walk asks for new pages all the time, but nearly all
// its pixels have the next coarser one.
bool TerrainVirtualTexture::_bursts() {
	if (feedback_data_frame == frame && float(feedback_cells - feedback_cells_held - feedback_cells_next) > BURST_SHARE * float(feedback_cells)) {
		burst_until = frame + BURST_FRAMES;
	}
	return frame < burst_until;
}

// How fast a page's ground moves across the screen for the camera's motion, in output pixels a frame. Turning is left
// out: it changes no page's level, and what it brings in stays in view once it stops.
float TerrainVirtualTexture::_page_speed(uint64_t p_key, const Vector3 &p_cam, double p_pix) {
	const int l = _key_level(p_key);
	const double ps = _page_size(l);
	const int side = _key_side(p_key);
	Vector3 c;
	if (side < 0) {
		const Vector2i p = _key_page(p_key);
		const PageRange &range = _page_range_top(l, p);
		c = Vector3((p.x + 0.5) * ps, CLAMP(p_cam.y, real_t(range.lo), real_t(range.hi)), (p.y + 0.5) * ps);
	} else {
		const Vector3i p = _key_side_page(p_key);
		const double lat = (p.x + 0.5) * ps, slab = (p.z + 0.5) * ps;
		c = Vector3(side < 2 ? slab : lat, (p.y + 0.5) * ps, side < 2 ? lat : slab);
	}
	const Vector3 to = c - p_cam;
	const double d2 = MAX(double(to.length_squared()), 0.25 * ps * ps);
	return float(Math::sqrt(double(motion.cross(to).length_squared())) / (d2 * p_pix));
}

// The page one level coarser that holds a page's ground, UINT64_MAX where that is the coarsest level (always resident;
// it has no side pages).
uint64_t TerrainVirtualTexture::_next_coarser_key(uint64_t p_key, int p_base) {
	const int l = _key_level(p_key) + 1;
	if (l >= p_base) {
		return UINT64_MAX;
	}
	const int side = _key_side(p_key);
	if (side < 0) {
		const Vector2i p = _key_page(p_key);
		return _key(l, Vector2i(p.x >> 1, p.y >> 1));
	}
	const Vector3i p = _key_side_page(p_key);
	return _side_key(l, side, p.x >> 1, p.y >> 1, p.z >> 1);
}

bool TerrainVirtualTexture::next_coarser() {
	return GLOBAL_GET_CACHED(bool, "rendering/terrain/virtual_texture/next_coarser");
}

void TerrainVirtualTexture::_missed_add(uint64_t p_key, uint64_t p_texels, uint64_t p_frames) {
	if (resident.has(p_key)) {
		return;
	}
	MissedEntry &e = missed[p_key];
	if (e.since == 0) {
		e.since = asks_frame - MIN(p_frames, asks_frame - 1);
	}
	e.texels += p_texels;
	e.seen = asks_frame;
}

// Whether a page not held has earned a bake that costs another asked-for page its place. The bake shades each texel of
// the slot with the same blend a pixel without the page runs (4090, 23 Dec 2026: 1.3 ms a page, 17.6 ns a texel, against
// 13.5 ns a pixel of the ground pass). It pays once the pixels it missed, over those the other page
// served, come to as many (rent or buy, which never costs more than twice the best choice made knowing what comes), or when
// they come so fast that they will within the time an ask is remembered, over MISSED_SETTLE frames at least: a single
// readback's count is mostly chance.
bool TerrainVirtualTexture::_missed_pays(uint64_t p_key) const {
	const MissedEntry *e = missed.getptr(p_key);
	if (!e) {
		return false;
	}
	const uint64_t bake = uint64_t(SLOT) * SLOT;
	return e->texels >= bake || e->texels * FEEDBACK_KEEP >= bake * MAX(frame - e->since, MISSED_SETTLE);
}

bool TerrainVirtualTexture::WalkView::operator==(const WalkView &p_other) const {
	if (cam != p_other.cam || plane_count != p_other.plane_count || pix != p_other.pix || plan != p_other.plan || base != p_other.base || c_floor != p_other.c_floor || sides != p_other.sides || relief != p_other.relief || serial != p_other.serial) {
		return false;
	}
	for (int i = 0; i < plane_count; i++) {
		if (planes[i] != p_other.planes[i]) {
			return false;
		}
	}
	return true;
}

bool TerrainVirtualTexture::WalkView::sees(const AABB &p_box) const {
	for (int i = 0; i < plane_count; i++) {
		// The box's corner farthest along the plane's normal (planes face out).
		const Vector3 &n = planes[i].normal;
		const Vector3 c = p_box.position + Vector3(n.x < 0.0 ? p_box.size.x : 0.0, n.y < 0.0 ? p_box.size.y : 0.0, n.z < 0.0 ? p_box.size.z : 0.0);
		if (planes[i].distance_to(c) > 0.0) {
			return false;
		}
	}
	return true;
}

// Too far from the other view for its pages to stand in for a frame.
bool TerrainVirtualTexture::WalkView::is_cut_from(const WalkView &p_other) const {
	return plan != p_other.plan || base != p_other.base || sides != p_other.sides || cam.distance_squared_to(p_other.cam) > 16.0 || forward.dot(p_other.forward) < 0.9;
}

// The pages within the view's bands, by distance. Reads the ground and p_view alone: a worker runs it.
void TerrainVirtualTexture::_walk_pages(const WalkView &p_view) {
	walk.valid = false;
	walk.view = p_view;
	walk.pages.clear();
	walk.priorities.clear();
	const Vector3 cam = p_view.cam;
	const double pix = p_view.pix;
	const double c_floor = p_view.c_floor;
	const Rect2 plan = p_view.plan;
	const int base = p_view.base;
	auto want = [&](uint64_t p_key, float p_priority) {
		if (!walk.priorities.has(p_key)) {
			walk.priorities.insert(p_key, p_priority);
			walk.pages.push_back({ p_key, p_priority });
		}
	};
	HashMap<uint64_t, float> off_view_parents;
	for (int l = 0; l < base; l++) {
		const double t = _texel(l);
		const double ps = _page_size(l);
		const Vector2i o(int(Math::floor(cam.x / ps)) - WINDOW / 2, int(Math::floor(cam.z / ps)) - WINDOW / 2);
		// Wanted in view while the footprint (d * pix) lies within [t, 2t): the shader reads the level at the floor of
		// its log2 and the atlas's second mip covers the octave above (0.9 t: a margin). Outside the view at a quarter
		// of the density.
		// A slope's footprint in plan is shorter down its fall line by its cosine and the shader takes the finer
		// level from that (within the anisotropy): a steep page is wanted out to 1 / cos farther. The faces past
		// max_slope keep the blend per pixel, so no page goes finer than that slope's.
		const double d_far = 2.0 * t / (pix * c_floor);
		// Pages within d_far of the camera in xz, inside the window and the world.
		const int px0 = MAX(o.x, int(Math::floor((cam.x - d_far) / ps)));
		const int px1 = MIN(o.x + WINDOW - 1, int(Math::floor((cam.x + d_far) / ps)));
		const int pz0 = MAX(o.y, int(Math::floor((cam.z - d_far) / ps)));
		const int pz1 = MIN(o.y + WINDOW - 1, int(Math::floor((cam.z + d_far) / ps)));
		const int wx0 = int(Math::floor(plan.position.x / ps)), wz0 = int(Math::floor(plan.position.y / ps));
		const int wx1 = int(Math::floor((plan.position.x + plan.size.x) / ps)), wz1 = int(Math::floor((plan.position.y + plan.size.y) / ps));
		for (int z = MAX(pz0, wz0); z <= MIN(pz1, wz1); z++) {
			for (int x = MAX(px0, wx0); x <= MIN(px1, wx1); x++) {
				const Rect2 r(x * ps, z * ps, ps, ps);
				const PageRange &range = _page_range_top(l, Vector2i(x, z));
				const float lo = range.lo, hi = range.hi;
				const double nx = CLAMP(double(cam.x), double(r.position.x), double(r.position.x + ps)) - cam.x;
				const double nz = CLAMP(double(cam.z), double(r.position.y), double(r.position.y + ps)) - cam.z;
				const double fx = MAX(Math::abs(cam.x - r.position.x), Math::abs(cam.x - (r.position.x + ps)));
				const double fz = MAX(Math::abs(cam.z - r.position.y), Math::abs(cam.z - (r.position.y + ps)));
				const double ny = cam.y > hi ? cam.y - hi : (cam.y < lo ? lo - cam.y : 0.0);
				const double fy = MAX(Math::abs(cam.y - lo), Math::abs(cam.y - hi));
				const double dn = Math::sqrt(nx * nx + nz * nz + ny * ny);
				const double df = Math::sqrt(fx * fx + fz * fz + fy * fy);
				const AABB box(Vector3(r.position.x, lo - 2.0, r.position.y), Vector3(ps, hi - lo + 4.0, ps));
				const bool in_view = p_view.sees(box);
				const double s = in_view ? 1.0 : 4.0;
				const float mt = range.tan;
				const double c = mt < 0.0f ? 1.0 : MAX(1.0 / Math::sqrt(1.0 + double(mt) * double(mt)), c_floor);
				const double lo_d = 0.9 * t / (pix * s);
				const double hi_d = 2.0 * t / (pix * s * c);
				if (df < lo_d || dn >= hi_d) {
					continue;
				}
				// In view first, then by the pixels a page serves: within its band a page holds (256 t / (d pix))^2
				// pixels at most whatever its level, so the nearer within its band (d pix / t smaller) the more.
				// Not coarse levels first (Battlefield 3's order, for a coarser fallback): this order is for views
				// without page feedback, and a full atlas keeps the pages worth the most pixels. With feedback the
				// coarser page of one that is missing is asked for by itself (next_asks, above).
				want(_key(l, Vector2i(x, z)), float((in_view ? 0.0f : IN_VIEW_OFFSET) + dn * pix / t));
				// Off view the relief is diced up to 5 times wider (dice_off_view), about 1.3 octaves over these pages'
				// density: the two pages over each come with it, a quarter and a sixteenth as many.
				if (p_view.relief && !in_view) {
					for (int up = 1; up <= 2 && l + up < base; up++) {
						const uint64_t pk = _key(l + up, Vector2i(x >> up, z >> up));
						if (!off_view_parents.has(pk)) {
							off_view_parents.insert(pk, float(IN_VIEW_OFFSET + dn * pix / (t * double(1 << up))));
						}
					}
				}
			}
		}
	}
	// Last: a page also in view keeps that priority.
	for (const KeyValue<uint64_t, float> &kv : off_view_parents) {
		want(kv.key, kv.value);
	}

	// Side pages: the cells with steep faces within each level's band. A face in its side's plane is foreshortened by
	// at most 1 / sqrt 3 (the shader takes the dominant axis), so the band reaches sqrt 3 farther, as for a page from
	// above on a slope. In plan, the level's page grid: the cell's sides and height range give the pages.
	if (p_view.sides) {
		const double c_side = 0.57735;
		for (int l = 0; l < base; l++) {
			const double t = _texel(l);
			const double ps = _page_size(l);
			const double reach = 2.0 * t / (pix * c_side);
			const int px0 = MAX(int(Math::floor((cam.x - reach) / ps)), int(Math::floor(plan.position.x / ps)));
			const int px1 = MIN(int(Math::floor((cam.x + reach) / ps)), int(Math::floor((plan.position.x + plan.size.x) / ps)));
			const int pz0 = MAX(int(Math::floor((cam.z - reach) / ps)), int(Math::floor(plan.position.y / ps)));
			const int pz1 = MIN(int(Math::floor((cam.z + reach) / ps)), int(Math::floor((plan.position.y + plan.size.y) / ps)));
			for (int z = pz0; z <= pz1; z++) {
				for (int x = px0; x <= px1; x++) {
					const Rect2 r(x * ps, z * ps, ps, ps);
					const PageRange &range = _page_range_side(l, Vector2i(x, z));
					if (range.face == 0) {
						continue;
					}
					const float *slo = range.side_lo, *shi = range.side_hi;
					const uint8_t face = range.face;
					for (int sd_i = 0; sd_i < SIDES; sd_i++) {
						if (!(face & (1 << sd_i)) || slo[sd_i] > shi[sd_i]) {
							continue;
						}
						const int y0 = MAX(int(Math::floor(slo[sd_i] / ps)), int(Math::floor((cam.y - reach) / ps)));
						const int y1 = MIN(int(Math::floor(shi[sd_i] / ps)), int(Math::floor((cam.y + reach) / ps)));
						for (int y = y0; y <= y1; y++) {
							const AABB box(Vector3(r.position.x, y * ps, r.position.y), Vector3(ps, ps, ps));
							const Vector3 nearest = box.position + (cam - box.position).clamp(Vector3(), box.size);
							const double dn = (cam - nearest).length();
							const double fx = MAX(Math::abs(cam.x - box.position.x), Math::abs(cam.x - (box.position.x + ps)));
							const double fy = MAX(Math::abs(cam.y - box.position.y), Math::abs(cam.y - (box.position.y + ps)));
							const double fz = MAX(Math::abs(cam.z - box.position.z), Math::abs(cam.z - (box.position.z + ps)));
							const double df = Math::sqrt(fx * fx + fy * fy + fz * fz);
							const bool in_view = p_view.sees(box);
							// A camera behind the slab's inner plane sees none of the faces that look this side's way.
							const Vector3 nrm = TerrainVirtualTextureGPU::side_normal(sd_i);
							if (nrm.dot(cam - (box.position + box.size * (Vector3(1, 1, 1) - nrm) * 0.5)) < 0.0) {
								continue;
							}
							const double sd = in_view ? 1.0 : 4.0;
							if (df < 0.9 * t / (pix * sd) || dn >= 2.0 * t / (pix * sd * c_side)) {
								continue;
							}
							// x sides: lateral z, slab x; z sides: lateral x, slab z.
							const uint64_t k = sd_i < 2 ? _side_key(l, sd_i, z, y, x) : _side_key(l, sd_i, x, y, z);
							want(k, float((in_view ? 0.0f : IN_VIEW_OFFSET) + dn * pix / t));
						}
					}
				}
			}
		}
	}
	walk.pages.sort();
	walk.valid = true;
}

// The pages the view asked for by the readbacks so far, most asked first (asked). _walk_run() runs it for the next update().
void TerrainVirtualTexture::_asks_gather(int p_base) {
	_feedback_take(p_base);
	asked.clear();
	if (!feedback_active) {
		return;
	}
	// Each page once, the first ask's priority.
	const auto want = [&](uint64_t p_key, float p_priority, float p_worth) {
		if (!asked.has(p_key)) {
			asked.insert(p_key, { p_priority, p_worth });
		}
	};
	// A page not held adds its asks to the next coarser one's: that serves its pixels meanwhile, and those of up to
	// three neighbours (Call of Duty's terrain adds a page's requests to its parents', Advances 2023). Once the page
	// is in, the coarser one's place is the first to go.
	HashMap<uint64_t, float> next_asks;
	if (next_coarser()) {
		for (const KeyValue<uint64_t, FeedbackEntry> &kv : feedback_keys) {
			const int *slot = resident.getptr(kv.key);
			const uint64_t parent = slot && slots[*slot].baked ? UINT64_MAX : _next_coarser_key(kv.key, p_base);
			if (parent != UINT64_MAX) {
				next_asks[parent] += kv.value.hits;
			}
		}
	}
	// Ranked by all that asks for it. Its worth counts the pixels of a missing page as _missed_add() does.
	const auto want_asked = [&](uint64_t p_key, float p_hits, float p_next) {
		want(p_key, 1.0f / (1.0f + p_hits + p_next), (p_hits + p_next * float(BLEND_PIXEL_TEXELS)) * feedback_hit_pixels);
	};
	for (const KeyValue<uint64_t, FeedbackEntry> &kv : feedback_keys) {
		const float *more = next_asks.getptr(kv.key);
		want_asked(kv.key, kv.value.hits, more ? *more : 0.0f);
	}
	// The relief is read at the dice spacing (displacement_dice_rate pixels, coarser when the triangles run out), one
	// or more levels above the page the pixel reads: the coarser pages over those from above come with them, their
	// asks added up (Call of Duty's terrain adds a page's requests to its parents', Advances 2023).
	if (relief) {
		HashMap<uint64_t, float> parents;
		for (const KeyValue<uint64_t, FeedbackEntry> &kv : feedback_keys) {
			if (_key_side(kv.key) >= 0) {
				continue;
			}
			Vector2i p = _key_page(kv.key);
			for (int l = _key_level(kv.key) + 1; l < MIN(_key_level(kv.key) + 1 + RELIEF_PARENTS, p_base); l++) {
				p = Vector2i(p.x >> 1, p.y >> 1);
				parents[_key(l, p)] += kv.value.hits;
			}
		}
		for (const KeyValue<uint64_t, float> &kv : parents) {
			const float *more = next_asks.getptr(kv.key);
			want_asked(kv.key, kv.value, more ? *more : 0.0f);
		}
	}
	for (const KeyValue<uint64_t, float> &kv : next_asks) {
		want_asked(kv.key, 0.0f, kv.value);
	}
}

void TerrainVirtualTexture::_walk_run(void *p_userdata) {
	if (!requests_raw.is_empty()) {
		perf_feature_set(PERF_GROUND_REQUESTS, requests_raw.size());
		requests_seen.clear();
		for (uint64_t v : requests_raw) {
			if (int *n = requests_seen.getptr(v)) {
				(*n)++;
			} else {
				requests_seen.insert(v, 1);
			}
		}
		requests_raw.clear();
		requests.clear();
		for (const KeyValue<uint64_t, int> &kv : requests_seen) {
			requests.push_back({ kv.key, kv.value });
		}
	}
	if (asks_ready) {
		_asks_gather(walk_view.base);
	}
	if (walk_due) {
		_walk_pages(walk_view);
	}
}

void TerrainVirtualTexture::_walk_launch(const WalkView &p_view) {
	PageFeedbackRD *pf = feedback ? PageFeedbackRD::get_singleton() : nullptr;
	if (pf) {
		feedback_serial = pf->take(feedback_serial, requests_raw);
	}
	walk_due = !walk.valid || !(p_view == walk.view);
	walk_view = p_view;
	perf_feature_add(walk_due ? PERF_GROUND_SEARCHES_WORKER : PERF_GROUND_SEARCHES_KEPT, 1);
	// Old asks fade and go without a readback too.
	asks_ready = pf && (!requests_raw.is_empty() || !feedback_keys.is_empty() || !missed.is_empty());
	asks_frame = frame + 1;
	asks_turns = pf ? pf->get_turns() : 1;
	if (walk_due || asks_ready) {
		walk_task = WorkerThreadPool::get_singleton()->add_template_task(this, &TerrainVirtualTexture::_walk_run, (void *)nullptr, true, SNAME("TerrainVirtualTextureWalk"));
	}
}

void TerrainVirtualTexture::walk_finish() {
	if (walk_task != WorkerThreadPool::INVALID_TASK_ID) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(walk_task);
		walk_task = WorkerThreadPool::INVALID_TASK_ID;
	}
}

void TerrainVirtualTexture::update(RID p_scenario, RID p_material, const AABB &p_world, const Transform3D &p_camera, const Projection &p_projection, real_t p_viewport_height, real_t p_render_scale) {
	// No RenderingDevice (headless, the dummy renderer, Compatibility): nothing to bake into.
	if (!RenderingDevice::get_singleton() || p_scenario.is_null() || p_material.is_null() || p_world.size.x <= 0.0 || p_world.size.z <= 0.0 || p_viewport_height <= 0.0) {
		return;
	}
	walk_finish();
	// Paused (rendering/terrain/virtual_texture/reads off): every pixel takes the blend per pixel through the same
	// shader, so a bench can time reads on and off within one launch. Resuming publishes ready again.
	if (paused) {
		feedback_active = false;
		feedback_keys.clear();
		missed.clear();
		requests.clear();
		asks_ready = false;
		if (published_ready) {
			published_ready = false;
			RS::get_singleton()->call_on_render_thread(callable_mp(gpu.ptr(), &TerrainVirtualTextureGPU::frame).bind(gpu, PackedInt32Array(), PackedFloat64Array(), PackedByteArray(), 0, PackedFloat32Array(), PackedFloat32Array(), p_scenario, p_material, Vector3i(atlas_pages, levels, compress), false, published_params2));
		}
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
		// Those pages are always held and nothing is read before they all are, so in a small cache they are fewer: a fifth
		// of it at most, with the row and column more that a world off the page grid takes. From 22 pages a side, 8 x 8.
		int cover = 8;
		while (cover > 1 && 5 * (cover + 1) * (cover + 1) > atlas_pages * atlas_pages) {
			cover--;
		}
		invalidate(Rect2(-1e9, -1e9, 2e9, 2e9));
		asks_ready = false; // by the old levels
		world = p_world;
		const double extent = MAX(world.size.x, world.size.z);
		levels = MAX_LEVELS;
		for (int l = 0; l < MAX_LEVELS; l++) {
			if (Math::ceil(extent / _page_size(l)) <= double(cover)) {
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
	// The pixel's angle (rad): the footprint at distance d is d * pix across the view. An output pixel's under an
	// upscaler (Unreal's virtual textures take the view's mip bias the same way), a drawn one's when supersampling.
	// The shader's footprint is the drawn pixel's: footprint_scale brings it to this one, so both name the same page.
	const double render_scale = p_render_scale > 0.0 ? double(p_render_scale) : 1.0;
	const double pix = 2.0 / (Math::abs(double(p_projection.columns[1][1])) * double(p_viewport_height) * MAX(render_scale, 1.0));
	const float footprint_scale = float(MIN(render_scale, 1.0));
	WalkView view;
	view.cam = cam;
	view.forward = -p_camera.basis.get_column(2).normalized();
	for (const Plane &pl : p_projection.get_projection_planes(p_camera)) {
		if (view.plane_count < 6) {
			view.planes[view.plane_count++] = pl;
		}
	}
	view.pix = pix;
	view.plan = plan;
	view.base = base;
	// With side pages a page from above serves only faces that look more up than along x or z (cos 1 / sqrt 3 at
	// worst, on a diagonal).
	view.sides = side_pages && !side_pyramid.is_empty() && !side_pyramid[0].is_empty();
	view.c_floor = MAX(MAX(double(max_slope_cos), 1.0 / double(anisotropy)), view.sides ? 0.57735 : 0.0);
	view.relief = relief;
	view.serial = range_serial;
	if (!walk.valid || !ready || view.is_cut_from(walk.view)) {
		_walk_pages(view);
		perf_feature_add(PERF_GROUND_SEARCHES_UPDATE, 1);
	}

	// What a page's bake takes in: from above the page's square over its height range; a side page its lateral by its
	// height by its slab, each with the border.
	const auto page_box = [this](uint64_t p_key) {
		const double t = _texel(_key_level(p_key));
		const double ps = _page_size(_key_level(p_key));
		const double b = BORDER * t;
		const int side = _key_side(p_key);
		if (side < 0) {
			const Vector2i p = _key_page(p_key);
			float lo, hi;
			_height_range(Rect2(p.x * ps, p.y * ps, ps, ps), lo, hi);
			return AABB(Vector3(p.x * ps - b, lo - 4.0, p.y * ps - b), Vector3(SLOT * t, hi - lo + 8.0, SLOT * t));
		}
		const Vector3i p = _key_side_page(p_key);
		const double lat = p.x * ps - b, y = p.y * ps - b, slab = p.z * ps - b;
		AABB box(side < 2 ? Vector3(slab, y, lat) : Vector3(lat, y, slab), Vector3(SLOT * t, SLOT * t, SLOT * t));
		const int axis = side < 2 ? 0 : 2;
		box.position[axis] -= side_margin;
		box.size[axis] += 2.0 * side_margin;
		return box;
	};

	// How the camera moved a frame, averaged over some ten; a cut is no motion.
	const Vector3 step = cam - motion_cam;
	motion_cam = cam;
	motion = step.length_squared() > 16.0 ? Vector3() : motion + (step - motion) * 0.1;

	// The pages the view asked for (GPU feedback), most asked first: ahead of the distance rule's, whose in-view
	// pages only take the slots left (a prefetch round the view; never evicting an asked-for page, their priority
	// being far above the eviction margin). Out of the view the distance rule stays (path-traced bounces, shadows).
	// Gathered since the last update() by its worker.
	ground_reports.clear();
	if (asks_ready && feedback) {
		SWAP(ground_reports, ground_reports_due);
	} else {
		asked.clear();
		feedback_active = false;
	}
	asks_ready = false;
	if (feedback && PageFeedbackRD::get_singleton()) {
		PageFeedbackRD::get_singleton()->request();
	}
	const float in_view_base = feedback_active ? 1000.0f : 0.0f;
	// The coarsest level: the whole world, always.
	{
		const double ps = _page_size(base);
		const int x0 = int(Math::floor(world.position.x / ps)), z0 = int(Math::floor(world.position.z / ps));
		const int x1 = int(Math::floor((world.position.x + world.size.x) / ps)), z1 = int(Math::floor((world.position.z + world.size.z) / ps));
		for (int z = z0; z <= z1; z++) {
			for (int x = x0; x <= x1; x++) {
				const uint64_t k = _key(base, Vector2i(x, z));
				if (!asked.has(k)) {
					asked.insert(k, { -1e9f, 0.0f });
				}
			}
		}
	}
	for (int l = 0; l < base; l++) {
		const double ps = _page_size(l);
		const Vector2i o(int(Math::floor(cam.x / ps)) - WINDOW / 2, int(Math::floor(cam.z / ps)) - WINDOW / 2);
		if (o != origin[l]) {
			origin[l] = o;
			level_dirty[l] = true;
			levels_dirty = true;
		}
	}

	// The walk's pages after the asked-for ones, each once.
	auto walk_priority = [&](float p_priority) {
		return p_priority < IN_VIEW_OFFSET ? p_priority + in_view_base : p_priority;
	};
	wanted_last_frame = int(walk.pages.size());
	for (const KeyValue<uint64_t, Ask> &kv : asked) {
		wanted_last_frame += walk.priorities.has(kv.key) ? 0 : 1;
	}
	perf_feature_set(PERF_GROUND_PAGES_WANTED, wanted_last_frame);
	if ((frame % 60) == 0 && OS::get_singleton()->has_environment("TERRAIN_VT_STATS")) {
		int top[MAX_LEVELS] = {}, sidec[MAX_LEVELS] = {}, out_view = 0;
		int asked_count = 0;
		for (const KeyValue<uint64_t, Ask> &kv : asked) {
			(_key_side(kv.key) < 0 ? top : sidec)[_key_level(kv.key)]++;
			asked_count += kv.value.priority < 1.0f ? 1 : 0;
		}
		for (const Want &w : walk.pages) {
			if (!asked.has(w.key)) {
				(_key_side(w.key) < 0 ? top : sidec)[_key_level(w.key)]++;
				out_view += w.priority >= IN_VIEW_OFFSET ? 1 : 0;
			}
		}
		String t = "VT wanted by level (top/side):";
		for (int l = 0; l < levels; l++) {
			t += vformat(" %d:%d/%d", l, top[l], sidec[l]);
		}
		int side_res = 0, side_baked = 0;
		for (const KeyValue<uint64_t, int> &kv : resident) {
			if (_key_side(kv.key) >= 0) {
				side_res++;
				side_baked += slots[kv.value].baked ? 1 : 0;
			}
		}
		print_line(t + vformat(" out of view %d, hash dropped %d, side resident %d baked %d, feedback %s asked %d (cells %d), bakes last 60 frames %d (%d stale) in %d groups", out_view, side_hash_dropped, side_res, side_baked, feedback_active ? "on" : "off", asked_count, feedback_cells, int(baked_total - stats_baked_mark), int(stale_total - stats_stale_mark), int(gpu->get_bake_batches() - stats_batches_mark)));
		for (int pt = 0; pt < 2; pt++) {
			int *n = ground_needs[pt];
			int all = 0;
			for (int i = 0; i < 8; i++) {
				all += n[i];
			}
			if (all > 0) {
				print_line(vformat("VT ground reports (%s): %d, served %.1f%%, page missing %.1f%%, not held by pages %.1f%%", pt ? "path traced" : "raster", all, 100.0 * n[0] / all, 100.0 * n[1] / all, 100.0 * (n[2] + n[5] + n[6] + n[7]) / all) + vformat(" (stones %.1f%%, the patch %.1f%%, prints on it %.1f%%, too steep %.1f%%), another face's page %.1f%%, not baked there %.1f%%", 100.0 * n[2] / all, 100.0 * n[5] / all, 100.0 * n[6] / all, 100.0 * n[7] / all, 100.0 * n[3] / all, 100.0 * n[4] / all));
			}
			for (int i = 0; i < 8; i++) {
				n[i] = 0;
			}
		}
		int hits[2] = {};
		int by[HIT_MAX] = {};
		for (int i = 0; i < 2 * HIT_MAX; i++) {
			hits[i / HIT_MAX] += ground_hits[i / HIT_MAX][i % HIT_MAX];
			by[i % HIT_MAX] += ground_hits[i / HIT_MAX][i % HIT_MAX];
			ground_hits[i / HIT_MAX][i % HIT_MAX] = 0;
		}
		if (hits[0] + hits[1] > 0) {
			// What the camera's hits on the ground run: round a character vertex() works out the place alone, on the
			// landscape all its varyings but the relief's fade. Bounces always read pages and are not counted.
			print_line(vformat("GROUND_HITS sampled=%d patch=%d landscape=%d page=%d short_coarser=%d layered=%d coarser=%d no_page=%d mixed=%d%s (path traced camera hits; page: the short shader alone, short_coarser: the same from a coarser page, the others a second one: their page with stones, ledges or prints on it, a coarser page, none, or the material mixed at the hit)", hits[0] + hits[1], hits[1], hits[0], by[HIT_PAGE], by[HIT_SHORT_COARSER], by[HIT_LAYERED], by[HIT_COARSER], by[HIT_NO_PAGE], by[HIT_MIXED], GLOBAL_GET_CACHED(bool, "rendering/terrain/virtual_texture/always_pages") && by[HIT_MIXED] > 0 ? " WRONG: always_pages is on" : ""));
		}
		{
			const GroundDrawn &gd = ground_drawn;
			const uint64_t *was = stats_drawn_mark.by;
			const uint64_t full = gd.by[GroundDrawn::FULL] - was[GroundDrawn::FULL];
			const uint64_t page = gd.by[GroundDrawn::PAGE] - was[GroundDrawn::PAGE];
			const uint64_t none = gd.by[GroundDrawn::NO_PAGE] - was[GroundDrawn::NO_PAGE];
			const uint64_t all = full + page + none;
			if (all > 0) {
				print_line(vformat("VT ground drawn (raster): %d reports, full material %.2f%%, pages %.2f%%, no page at all %.2f%%", all, 100.0 * full / all, 100.0 * page / all, 100.0 * none / all));
			}
			stats_drawn_mark = gd;
		}
		if (feedback_active) {
			// The share of the asking pixels whose page is held, and how many pages, most asked for first, cover a share.
			LocalVector<float> worth;
			double sum = 0.0;
			for (const KeyValue<uint64_t, FeedbackEntry> &kv : feedback_keys) {
				worth.push_back(-kv.value.hits);
				sum += kv.value.hits;
			}
			worth.sort();
			const float shares[] = { 0.5f, 0.75f, 0.9f, 0.95f, 0.99f };
			int pages[5] = {};
			double run = 0.0;
			int at = 0;
			for (uint32_t i = 0; i < worth.size(); i++) {
				run -= worth[i];
				while (at < 5 && run >= shares[at] * sum) {
					pages[at++] = int(i) + 1;
				}
			}
			print_line(vformat("VT feedback: %d%% of %d asking cells read a held page, %.1f%% the next coarser one; pages for 50/75/90/95/99%% of them: %d/%d/%d/%d/%d of %d asked, %d slots", int(100.0 * feedback_cells_held / MAX(feedback_cells, 1)), feedback_cells, 100.0 * feedback_cells_next / MAX(feedback_cells, 1), pages[0], pages[1], pages[2], pages[3], pages[4], worth.size(), slots.size()));
		}
		stats_baked_mark = baked_total;
		stats_batches_mark = gpu->get_bake_batches();
		stats_stale_mark = stale_total;
	}
	_sun_update(p_scenario);
	stale_wanted = 0;
	bool edited = false; // a page asked for whose ground was edited: its pixels read a coarser one until it is baked
	// Wanted pages already held stay; the rest queue for a bake.
	LocalVector<Want> missing;
	for (Slot &slot : slots) {
		if (slot.key == UINT64_MAX) {
			continue;
		}
		float priority;
		slot.worth = 0.0f;
		if (const Ask *a = asked.getptr(slot.key)) {
			priority = a->priority;
			slot.worth = a->worth;
			if (feedback_active) {
				slot.asked = frame;
			}
		} else if (const float *w = walk.priorities.getptr(slot.key)) {
			priority = walk_priority(*w);
		} else {
			continue;
		}
		slot.used = frame;
		slot.priority = priority;
		if (!slot.baked) {
			missing.push_back({ slot.key, priority });
			edited = edited || slot.asked == frame;
		} else if (slot.stale) {
			// After every page that is missing, coarse to fine as the rest: the old page reads meanwhile.
			// Those asked for (under 1) first. The coarsest level's own priority, below zero, would put all of it before them.
			missing.push_back({ slot.key, (priority < 0.0f ? 1.0f : priority) + 1e8f });
			stale_wanted++;
		}
	}
	const bool steady = steady_budget < bake_budget && feedback_active && !_bursts() && !edited;
	for (const KeyValue<uint64_t, Ask> &kv : asked) {
		if (!resident.has(kv.key)) {
			float priority = kv.value.priority;
			if (steady && priority > 0.0f) {
				// With few bakes a frame, the pages that serve the most pixels for the longest come first. A page is left
				// behind for a coarser or a finer one as the ground under it moves across the screen, so its time goes
				// with one over that speed (pixels a frame; one frame at least). Call of Duty's terrain biases against its
				// finest pages by the camera's speed for the same end (Etienne, Advances 2023).
				priority = 1.0f / (1.0f + (1.0f / priority - 1.0f) / (1.0f + _page_speed(kv.key, cam, pix)));
			}
			missing.push_back({ kv.key, priority });
		}
	}
	missing.sort();
	// A walk leaves pages missing all the time, so the stale ones behind them would never bake: with few bakes a frame,
	// the last goes to one of them.
	const uint32_t stale_at = missing.size() - stale_wanted;

	PackedInt32Array bakes;
	PackedFloat64Array rects;
	// Bakes wait for the bake pass's pipelines (none before the framebuffer exists, which hands its format to the
	// renderer to compile them): a bake that found one still compiling stalled the frame until it was (78 s on a cold
	// 4090 driver cache, 14 Dec 2026). Meanwhile every pixel keeps the blend per pixel, as a missing page does.
	if (bake_ready_material != p_material) {
		bake_ready_material = p_material;
		bake_ready = false;
	}
	if (gpu->is_created() && !bake_ready) {
		bake_ready = RS::get_singleton()->scenario_bake_material_is_ready(p_scenario, p_material, p_world);
		if (bake_ready) {
			const String msg = vformat("[TerrainVT] bake pipelines ready after %d frames", int(frame - bake_wait_from));
			if (OS::get_singleton()->has_environment("TERRAIN_VT_STATS")) {
				print_line(msg);
			} else {
				print_verbose(msg);
			}
		}
	} else if (!gpu->is_created()) {
		bake_wait_from = frame;
	}
	// The first pages wait the few frames until the sun is known and with the shader, not baked twice.
	const bool sun_wait = ledge_shadow && resident.is_empty() && (frame < sun_start + 4 || !sun_marked);
	const int budget = !(gpu->is_created() && bake_ready) || sun_wait ? 0 : ready ? (steady ? steady_budget : bake_budget)
																				  : INT32_MAX;
	int baked = 0;
	// Every held page was asked for lately: from here on a page takes a place only if it pays for its bake. The tail of
	// the asks is long (300 pages for the last hundredth of the pixels), seen by a pixel in 64 now and then: ranked by such
	// counts alone, those pages traded places without end, ten bakes a frame with the camera still. Lately, not now: a
	// page of a few pixels goes unseen for FEEDBACK_KEEP frames now and then, and gave its place up to come back a moment
	// later, a bake a frame in a view at walking height (4090, 24 Dec 2026: 1.1 of 48 ms).
	LocalVector<uint64_t> asked_lately; // per slot, once needed: when the page was last asked for, 0 not lately or out of view
	bool all_asked = false;
	place_worth = 0.0f;
	bool full = false; // no slot for a missing page: none for any worth less either (the list is by worth)
	uint32_t missing_at = 0;
	uint32_t walk_at = 0;
	// The best page left of both lists. The walk's end once no slot is left for them: they are thousands, worth less than
	// any asked for.
	auto next_missing = [&](Want &r_want) {
		if (steady && stale_wanted > 0 && baked == budget - 1 && missing_at <= stale_at && (budget > 1 || frame % 2 == 0)) {
			r_want = missing[stale_at];
			missing_at = stale_at + 1;
			return true;
		}
		while (!full && !all_asked && walk_at < walk.pages.size() && (resident.has(walk.pages[walk_at].key) || asked.has(walk.pages[walk_at].key))) {
			walk_at++;
		}
		// With few bakes a frame, those nobody asked for take one, and only where nothing else needs it: while walking they
		// are left behind before they are seen as often as not.
		const bool walk_left = !full && !all_asked && walk_at < walk.pages.size() && !(steady && baked > 0);
		if (walk_left) {
			r_want = { walk.pages[walk_at].key, walk_priority(walk.pages[walk_at].priority) };
		}
		if (missing_at < missing.size() && (!walk_left || missing[missing_at] < r_want)) {
			r_want = missing[missing_at++];
			return true;
		}
		walk_at += walk_left ? 1 : 0;
		return walk_left;
	};
	Want next;
	while (baked < budget && next_missing(next)) {
		const uint64_t k = next.key;
		const int l = _key_level(k);
		const int side = _key_side(k);
		int slot = -1;
		if (const int *s = resident.getptr(k)) {
			slot = *s; // held but stale: baked again in place
			stale_total++;
		} else if (full) {
			continue;
		} else if (!free_slots.is_empty()) {
			slot = free_slots[free_slots.size() - 1];
			free_slots.resize(free_slots.size() - 1);
		} else if (all_asked && next.priority >= 0.0f && !_missed_pays(k)) {
			continue;
		} else {
			if (asked_lately.is_empty()) {
				asked_lately.resize(slots.size());
				for (uint32_t j = 0; j < slots.size(); j++) {
					const Slot &c = slots[j];
					const bool lately = feedback_active && c.key != UINT64_MAX && c.asked > 0 && frame - c.asked <= HELD_KEEP;
					asked_lately[j] = lately && (c.asked == frame || view.sees(page_box(c.key))) ? c.asked : 0;
				}
				for (int b = 1; b < bakes.size(); b += 3) {
					asked_lately[bakes[b]] = UINT64_MAX; // baked before the first page had to give way
				}
			}
			// The page in view not asked for the longest gives way (never the coarsest level's), after those out of view
			// or not asked for in HELD_KEEP frames, or any without page feedback: of these the least recently wanted, then
			// the one that serves the least.
			for (uint32_t j = 0; j < slots.size(); j++) {
				const Slot &c = slots[j];
				if (c.key == UINT64_MAX || (_key_level(c.key) == base && _key_side(c.key) < 0)) {
					continue;
				}
				if (slot >= 0) {
					const Slot &v = slots[slot];
					if (asked_lately[j] != asked_lately[slot]) {
						if (asked_lately[j] > asked_lately[slot]) {
							continue;
						}
					} else if (c.used != v.used ? c.used > v.used : (c.worth != v.worth ? c.worth > v.worth : c.priority <= v.priority)) {
						continue;
					}
				}
				slot = int(j);
			}
			// One wanted now by distance only for one worth clearly more (a margin against two pages trading places as the
			// camera creeps), one asked for not for the distance's sake.
			const bool in_use = slot >= 0 && asked_lately[slot] > 0;
			if (slot < 0 || asked_lately[slot] == UINT64_MAX || (in_use ? next.priority > 1.0f : slots[slot].used == frame && slots[slot].priority <= next.priority * 1.25f + 0.05f)) {
				// Every held page is worth as much: the rest wait (their pixels keep the blend per pixel). The stale
				// pages held further down the list still bake again in place: with more pages wanted than the atlas
				// holds, a break here left every page baked while the ground streamed in coarse never rebaked.
				full = true;
				continue;
			}
			if (in_use) {
				all_asked = true;
				place_worth = slots[slot].worth;
				if (next.priority >= 0.0f && !_missed_pays(k)) { // the coarsest level's always come
					continue;
				}
			}
			const int ol = _key_level(slots[slot].key);
			if (_key_side(slots[slot].key) >= 0) {
				side_dirty = true;
			} else {
				level_dirty[ol] = true;
			}
			resident.erase(slots[slot].key);
		}
		slots[slot].key = k;
		slots[slot].used = frame;
		const Ask *ask = asked.getptr(k);
		slots[slot].priority = next.priority >= 1e8f ? next.priority - 1e8f : next.priority; // a stale page's own
		slots[slot].worth = ask ? ask->worth : 0.0f;
		slots[slot].asked = feedback_active && ask ? frame : 0;
		if (!asked_lately.is_empty()) {
			asked_lately[slot] = UINT64_MAX; // this frame's bake: no other page takes its place at once
		}
		slots[slot].baked = true; // in this frame's bakes, before anything draws
		slots[slot].stale = false;
		resident[k] = slot;
		if (side < 0) {
			level_dirty[l] = true;
		} else {
			side_dirty = true;
		}
		const AABB box = page_box(k);
		bakes.push_back(l);
		bakes.push_back(slot);
		bakes.push_back(side);
		rects.push_back(box.position.x);
		rects.push_back(box.position.y);
		rects.push_back(box.position.z);
		rects.push_back(box.size.x);
		rects.push_back(box.size.y);
		rects.push_back(box.size.z);
		baked++;
	}
	baked_last_frame = baked;
	baked_total += baked;
	perf_feature_add(PERF_GROUND_PAGES_BAKED, baked);
	perf_feature_add(PERF_GROUND_PAGE_BURSTS, steady || steady_budget >= bake_budget ? 0 : 1);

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
			if (!slots[kv.value].baked || _key_side(kv.key) >= 0) {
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

	// The side pages' hash table (open addressing, SIDE_PROBES linear probes; the shader probes the same). A page
	// that finds no entry within them is not found: its pixels keep the blend per pixel.
	PackedFloat32Array side_hash;
	if (side_dirty || !gpu->is_created()) {
		side_dirty = false;
		side_hash.resize(SIDE_HASH * SIDE_HASH * 4);
		float *h = side_hash.ptrw();
		for (int i = 0; i < SIDE_HASH * SIDE_HASH; i++) {
			h[i * 4 + 0] = h[i * 4 + 1] = h[i * 4 + 2] = 0.0f;
			h[i * 4 + 3] = -1.0f;
		}
		side_hash_dropped = 0;
		for (const KeyValue<uint64_t, int> &kv : resident) {
			const int side = _key_side(kv.key);
			if (side < 0 || !slots[kv.value].baked) {
				continue;
			}
			const int l = _key_level(kv.key);
			const Vector3i p = _key_side_page(kv.key);
			const uint32_t start = _side_hash(l, side, p.x, p.y, p.z);
			bool placed = false;
			for (int j = 0; j < SIDE_PROBES && !placed; j++) {
				float *e = h + ((start + j) & uint32_t(SIDE_HASH * SIDE_HASH - 1)) * 4;
				if (e[3] < 0.0f) {
					e[0] = float(p.x);
					e[1] = float(p.y);
					e[2] = float(p.z);
					e[3] = float(kv.value + 4096 * (l * 4 + side));
					placed = true;
				}
			}
			side_hash_dropped += placed ? 0 : 1;
		}
	}

	// z: the footprint's scale (TerrainVirtualTextureGPU::frame divides it into level 0's texel; the global's z says compressed).
	// w: 1 side pages, + 2 the shader writes page feedback, + 4 the path tracer's hits report too (statistics only).
	static const bool stats = OS::get_singleton()->has_environment("TERRAIN_VT_STATS");
	// z's sign: negative, pixels whose page is missing read the next coarser one.
	const Vector4 params2(anisotropy, max_slope_cos, next_coarser() ? -footprint_scale : footprint_scale, (side_pages ? 1.0 : 0.0) + (feedback && PageFeedbackRD::get_singleton() ? (stats ? 6.0 : 2.0) : 0.0));
	if (!bakes.is_empty() || dirty_mask || !level_data.is_empty() || !side_hash.is_empty() || !gpu->is_created() || params2 != published_params2 || ready != published_ready) {
		published_params2 = params2;
		published_ready = ready;
		RS::get_singleton()->call_on_render_thread(callable_mp(gpu.ptr(), &TerrainVirtualTextureGPU::frame).bind(gpu, bakes, rects, indirection, dirty_mask, level_data, side_hash, p_scenario, p_material, Vector3i(atlas_pages, levels, compress), ready, params2));
	}
	_walk_launch(view);
}

// What each compressed atlas holds, from the bake's layers: the layer, its first and second channel and the kind of block.
enum {
	BLOCK_COLOR, // four channels: BC3 (BC1 of the first three, BC4 of the fourth) or ASTC
	BLOCK_PAIR, // two: BC5 or EAC RG11
	BLOCK_SINGLE, // one: BC4, copied as is without a stitch
};
static const int BLOCK_TABLE[2][TerrainVirtualTextureGPU::ATLASES][4] = {
	// 0: sqrt albedo, roughness; 1: normal x, z, porosity, baked; 2: rock, scree, sand, bare; 3: gully, till, depth, ledge
	// horizon; the relief.
	{
			{ 0, 0, 3, BLOCK_COLOR },
			{ 1, 0, 1, BLOCK_PAIR },
			{ 1, 2, 3, BLOCK_PAIR },
			{ 2, 0, 1, BLOCK_PAIR },
			{ 2, 2, 3, BLOCK_PAIR },
			{ 3, 0, 1, BLOCK_PAIR },
			{ 3, 2, 3, BLOCK_PAIR }, // a side page's depth in its slab, and the spare channel
			{ TerrainVirtualTextureGPU::RELIEF_LAYER, 0, -1, BLOCK_SINGLE },
	},
	// The compact layout (the Mobile renderer). 0: sqrt albedo, baked; 1: normal x, z, roughness, porosity; 2 and 3 as above.
	{
			{ 0, 0, 3, BLOCK_COLOR },
			{ 1, 0, 1, BLOCK_PAIR },
			{ 1, 2, 3, BLOCK_PAIR },
			{ 2, 0, 3, BLOCK_COLOR },
			{ 3, 0, 3, BLOCK_COLOR },
	},
};

// A batch's pages into an atlas, both mips, as one command: copy by copy, each waited for the one before it.
template <typename F>
void TerrainVirtualTextureGPU::_copy_pages(RenderingDevice *p_rd, int p_atlas, int p_count, const Vector3 *p_to, int p_side, F p_from) {
	FixedVector<RD::TextureCopyRegion, LANES * 2> copies;
	for (int k = 0; k < p_count; k++) {
		for (int m = 0; m < 2; m++) {
			RD::TextureCopyRegion c;
			c.from_texture = p_from(k, m);
			c.to = m ? p_to[k] * 0.5 : p_to[k];
			c.size = Vector3(p_side >> m, p_side >> m, 1);
			c.dst_mipmap = m;
			copies.push_back(c);
		}
	}
	p_rd->texture_copy_regions(rd_atlas[p_atlas], Span<RD::TextureCopyRegion>(copies.ptr(), copies.size()));
}

void TerrainVirtualTextureGPU::frame(Ref<TerrainVirtualTextureGPU> p_self, const PackedInt32Array &p_bakes, const PackedFloat64Array &p_bake_rects, const PackedByteArray &p_indirection, int p_dirty_levels, const PackedFloat32Array &p_levels, const PackedFloat32Array &p_side_hash, RID p_scenario, RID p_material, const Vector3i &p_layout, bool p_ready, const Vector4 &p_params2) {
	RenderingDevice *rd = RenderingDevice::get_singleton();
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rd) {
		return; // update() schedules nothing without one; a frame queued as the device went away
	}
	const int pages_a_side = p_layout.x;
	const int levels = p_layout.y;
	const int atlas_px = pages_a_side * SLOT;
	if (!created.is_set()) {
		compact = OS::get_singleton()->get_current_rendering_method() == "mobile";
		lane_count = compact ? 2 : LANES;
		RD::TextureFormat tf;
		tf.texture_type = RD::TEXTURE_TYPE_2D;
		tf.width = SLOT;
		tf.height = SLOT;
		const RD::DataFormat depth_format = rd->texture_is_format_supported_for_usage(RD::DATA_FORMAT_D32_SFLOAT, RD::TEXTURE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT) ? RD::DATA_FORMAT_D32_SFLOAT : RD::DATA_FORMAT_X8_D24_UNORM_PACK32;
		for (int k = 0; k < lane_count; k++) {
			Lane &lane = lanes[k];
			tf.format = RD::DATA_FORMAT_R8G8B8A8_UNORM;
			tf.usage_bits = RD::TEXTURE_USAGE_COLOR_ATTACHMENT_BIT | RD::TEXTURE_USAGE_CAN_COPY_FROM_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT;
			for (int i = 0; i < LAYERS; i++) {
				lane.scratch[i] = rd->texture_create(tf, RD::TextureView());
			}
			{
				RD::TextureFormat rf = tf;
				rf.usage_bits = RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_CAN_COPY_FROM_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT;
				lane.scratch[RELIEF_LAYER] = rd->texture_create(rf, RD::TextureView());
			}
			tf.format = RD::DATA_FORMAT_R32_SFLOAT;
			lane.scratch_depth = rd->texture_create(tf, RD::TextureView());
			tf.format = depth_format;
			tf.usage_bits = RD::TEXTURE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
			lane.depth = rd->texture_create(tf, RD::TextureView());
			Vector<RID> fb;
			for (int i = 0; i < LAYERS; i++) {
				fb.push_back(lane.scratch[i]);
			}
			fb.push_back(lane.scratch_depth);
			fb.push_back(lane.depth);
			lane.fb = rd->framebuffer_create(fb);
		}

		const bool ds_ok = _downsample_init(rd);
		ERR_FAIL_COND_MSG(!ds_ok, "Terrain virtual texture: the second mip's shader failed.");
		// The atlases: compressed (BC3 albedo and roughness, BC5 pairs; Far Cry 4 and Call of Duty compress their
		// pages on the GPU as they bake them), or the bake's four RGBA8 layers as they are. Two mips each.
		auto sampled = [&](RD::DataFormat p_format) {
			return rd->texture_is_format_supported_for_usage(p_format, RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_CAN_COPY_TO_BIT);
		};
		// BERLENGA_SCANS_MOBILE_FORMATS=1 takes the phone formats on any device that samples them, as it does for the
		// scans (scan_texture_bc7.cpp).
		const bool force_phone = OS::get_singleton()->get_environment("BERLENGA_SCANS_MOBILE_FORMATS") == "1";
		const bool bc = !force_phone && sampled(RD::DATA_FORMAT_BC5_UNORM_BLOCK) && sampled(RD::DATA_FORMAT_BC3_UNORM_BLOCK);
		phone_blocks = p_layout.z != 0 && compact && !bc && sampled(RD::DATA_FORMAT_ASTC_4x4_UNORM_BLOCK) && sampled(RD::DATA_FORMAT_EAC_R11G11_UNORM_BLOCK) && _phone_blocks_init(rd);
		rd_compressed = phone_blocks || (p_layout.z != 0 && bc && _bc_init(rd));
		tf.width = atlas_px;
		tf.height = atlas_px;
		tf.mipmaps = 2;
		tf.usage_bits = RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_CAN_COPY_TO_BIT;
		const int atlases = rd_compressed ? _atlases() : _layers();
		for (int i = 0; i < atlases; i++) {
			tf.format = RD::DATA_FORMAT_R8G8B8A8_UNORM;
			if (rd_compressed) {
				switch (BLOCK_TABLE[compact][i][3]) {
					case BLOCK_COLOR:
						tf.format = phone_blocks ? RD::DATA_FORMAT_ASTC_4x4_UNORM_BLOCK : RD::DATA_FORMAT_BC3_UNORM_BLOCK;
						break;
					case BLOCK_PAIR:
						tf.format = phone_blocks ? RD::DATA_FORMAT_EAC_R11G11_UNORM_BLOCK : RD::DATA_FORMAT_BC5_UNORM_BLOCK;
						break;
					case BLOCK_SINGLE:
						tf.format = RD::DATA_FORMAT_BC4_UNORM_BLOCK;
						break;
				}
			}
			rd_atlas[i] = rd->texture_create(tf, RD::TextureView());
			rd->set_resource_name(rd_atlas[i], "Terrain VT atlas " + itos(i));
		}
		tf.mipmaps = 1;
		// Ahead of the first bake: the renderer compiles the bake pass's pipelines with the material's others.
		rs->scenario_bake_material_prepare(lanes[0].fb);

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

		// The shader reads eight: uncompressed, the pairs come from the bake's layers (1 and 2 from layer 1, 3 and 4
		// from layer 2, 5 and 6 from layer 3; terrain_vt_params2.z 0 tells it to take the second of each from .ba),
		// 7 (the relief, .r) from the packed relief layer.
		// The compact layout: atlases 1 and 2 from layer 1, 3 and 4 from layers 2 and 3.
		static const int uncompressed_layer[2][ATLASES] = { { 0, 1, 1, 2, 2, 3, 3, RELIEF_LAYER }, { 0, 1, 1, 2, 3 } };
		for (int i = 0; i < atlases; i++) {
			tex_atlas[i] = rs->texture_rd_create(rd_atlas[i]);
		}
		for (int i = 0; i < _atlases(); i++) {
			rs->global_shader_parameter_set(StringName("terrain_vt_atlas" + itos(i)), tex_atlas[rd_compressed ? i : uncompressed_layer[compact][i]]);
		}
		tex_indirection = rs->texture_rd_create(rd_indirection);
		tex_levels = rs->texture_rd_create(rd_levels);
		rs->global_shader_parameter_set("terrain_vt_indirection", tex_indirection);
		rs->global_shader_parameter_set("terrain_vt_levels", tex_levels);
		tf.format = RD::DATA_FORMAT_R32G32B32A32_SFLOAT;
		tf.width = SIDE_HASH;
		tf.height = SIDE_HASH;
		rd_side_hash = rd->texture_create(tf, RD::TextureView());
		rd->texture_clear(rd_side_hash, Color(0, 0, 0, -1), 0, 1, 0, 1);
		tex_side_hash = rs->texture_rd_create(rd_side_hash);
		rs->global_shader_parameter_set("terrain_vt_side_hash", tex_side_hash);
		created.set();
	}

	// Each page: the material's bake pass into the scratch target, then into its slot. From above, an orthographic
	// camera looking down; a side page, one looking against its side's normal from the slab's outer face, so the
	// faces that look that way are the ones it sees (back faces culled).
	const int count = p_bakes.size() / 3;
	// --gpu-profile: the pages' bakes, mips and compression as their own line (until the next timestamp).
	if (count > 0) {
		RENDER_TIMESTAMP("Terrain VT Bake");
		rd->draw_command_begin_label("Terrain VT Bake");
	}
	// A frame's pages bake together, a lane each: every one drawn, then every one compressed. One after the other, each waited
	// for the page before it to be compressed, and a page is far too few pixels to fill a large GPU.
	Vector3 to[LANES];
	const int group = CLAMP(group_size.get(), 1, lane_count);
	int k = 0; // the page's lane
	for (int j = 0; j < count; j++) {
		Lane &lane = lanes[k];
		const int slot = p_bakes[j * 3 + 1];
		const int side = p_bakes[j * 3 + 2];
		const AABB box(Vector3(p_bake_rects[j * 6 + 0], p_bake_rects[j * 6 + 1], p_bake_rects[j * 6 + 2]), Vector3(p_bake_rects[j * 6 + 3], p_bake_rects[j * 6 + 4], p_bake_rects[j * 6 + 5]));
		Transform3D cam;
		Projection proj;
		if (side < 0) {
			// Looking down -Y, screen right +X, screen up -Z. Read back, a page's v runs toward -Z (checked by a bake
			// that wrote its world position): the shader flips v.
			const double size = box.size.x;
			cam.basis = Basis(Vector3(1, 0, 0), Vector3(0, 0, -1), Vector3(0, 1, 0));
			cam.origin = Vector3(box.position.x + size * 0.5, box.position.y + box.size.y + 1.0, box.position.z + size * 0.5);
			const real_t half = size * 0.5;
			proj.set_orthogonal(-half, half, -half, half, 0.5, box.size.y + 2.0);
		} else {
			// Back along the side's normal, up +Y, right = up x back. Its v runs up +Y, u along right.
			const Vector3 back = side_normal(side);
			const Vector3 right = Vector3(0, 1, 0).cross(back);
			cam.basis = Basis(right, Vector3(0, 1, 0), back);
			const real_t size = box.size.y;
			cam.origin = box.get_center() + back * (size * 0.5);
			const real_t half = size * 0.5;
			// The box is deeper than the slab by the margin on each side (set_side_margin): what lies there shows only
			// where the slab holds nothing (the bake pass's bake_margin_depth()).
			const real_t margin = MAX(((side < 2 ? box.size.x : box.size.z) - size) * 0.5, 0.0);
			proj.set_orthogonal(-half, half, -half, half, -margin, size + margin);
		}
		rs->scenario_bake_material(p_scenario, p_material, box, cam, proj, lane.fb, Rect2i(0, 0, SLOT, SLOT));
		// Debug: TERRAIN_VT_DUMP=<dir> writes the first side pages' bake layers 0 and 3 as PNGs.
		static int dumped = 0;
		if (side >= 0 && dumped < 16 && OS::get_singleton()->has_environment("TERRAIN_VT_DUMP")) {
			const String dir = OS::get_singleton()->get_environment("TERRAIN_VT_DUMP");
			for (int ly : { 0, 2, 3 }) {
				Ref<Image> im = Image::create_from_data(SLOT, SLOT, false, Image::FORMAT_RGBA8, rd->texture_get_data(lane.scratch[ly], 0));
				im->save_png(dir.path_join(vformat("side%d_s%d_v%d_b%.4f_%.4f_%.4f_w%.5f_l%d.png", dumped, side, p_bakes[j * 3], box.position.x, box.position.y, box.position.z, box.size.x, ly)));
			}
			dumped++;
		}
		// The second mip: SLOT is a multiple of 8, so the slot's half sits at the half origin, on whole BC blocks.
		to[k] = Vector3((slot % pages_a_side) * SLOT, (slot / pages_a_side) * SLOT, 0);
		// A group's copies are one command, in no order: a slot baked twice in a frame goes in two groups, the later page last.
		bool again = false;
		for (int i = 0; i <= k && j + 1 < count; i++) {
			again = again || p_bakes[(j - i) * 3 + 1] == p_bakes[(j + 1) * 3 + 1];
		}
		if (k + 1 < group && j + 1 < count && !again) {
			k++;
			continue; // the next lane's page first
		}
		const int pages = k + 1;
		k = 0;
		bake_batches.increment();
		perf_feature_add(PERF_GROUND_BAKE_GROUPS, 1);
		if (phone_blocks) {
			_phone_blocks_pages(rd, pages, to);
		} else if (rd_compressed) {
			_bc_pages(rd, pages, to); // the second mip's box average inside
		} else {
			RD::ComputeListID cl = rd->compute_list_begin();
			_half_mips(rd, cl, pages);
			rd->compute_list_end();
			for (int i = 0; i < _layers(); i++) {
				_copy_pages(rd, i, pages, to, SLOT, [&](int p_lane, int p_mip) { return p_mip ? lanes[p_lane].half[i] : lanes[p_lane].scratch[i]; });
			}
		}
	}

	if (count > 0) {
		rd->draw_command_end_label();
		RENDER_TIMESTAMP("Terrain VT Tables");
	}
	if (p_dirty_levels && !p_indirection.is_empty()) {
		rd->texture_update(rd_indirection, 0, p_indirection);
	}
	if (!p_levels.is_empty()) {
		rd->texture_update(rd_levels, 0, p_levels.to_byte_array());
	}
	if (!p_side_hash.is_empty()) {
		rd->texture_update(rd_side_hash, 0, p_side_hash.to_byte_array());
	}
	rs->global_shader_parameter_set("terrain_vt_params", Vector4(float(LEVEL0_TEXEL) / MAX(Math::abs(float(p_params2.z)), 0.01f), float(levels), float(atlas_px), !p_ready ? 0.0f : (p_params2.z < 0.0 ? 2.0f : 1.0f)));
	rs->global_shader_parameter_set("terrain_vt_params2", Vector4(p_params2.x, p_params2.y, rd_compressed ? 1.0f : 0.0f, p_params2.w));
}

// The second mip: each layer's 2x2 box average.
void TerrainVirtualTextureGPU::_half_mips(RenderingDevice *p_rd, int64_t p_list, int p_count) {
	if (!compact) {
		_relief_pack(p_rd, p_list, p_count);
	}
	p_rd->compute_list_bind_compute_pipeline(p_list, ds_pipeline);
	const int g = (SLOT / 2 + 7) / 8;
	for (int k = 0; k < p_count; k++) {
		for (int i = 0; i < _layers(); i++) {
			p_rd->compute_list_bind_uniform_set(p_list, lanes[k].ds_set[i], 0);
			p_rd->compute_list_dispatch(p_list, g, g, 1);
		}
	}
}

bool TerrainVirtualTextureGPU::_phone_blocks_init(RenderingDevice *p_rd) {
	const char *versions[2] = { "astc", "eac" };
	Ref<RDShaderFile> file;
	file.instantiate();
	if (file->parse_versions_from_text(terrain_page_blocks_glsl) != OK) {
		file->print_errors("Terrain virtual texture: ASTC and EAC compression shader");
		return false;
	}
	for (int i = 0; i < 2; i++) {
		pb_shader[i] = p_rd->shader_create_from_spirv(file->get_spirv_stages(versions[i]));
		if (pb_shader[i].is_null()) {
			_bc_free(p_rd);
			return false;
		}
		pb_pipeline[i] = p_rd->compute_pipeline_create(pb_shader[i]);
	}
	for (int k = 0; k < lane_count; k++) {
		Lane &lane = lanes[k];
		for (int m = 0; m < 2; m++) {
			RD::TextureFormat tf;
			tf.texture_type = RD::TEXTURE_TYPE_2D;
			tf.width = SLOT_BLOCKS >> m;
			tf.height = SLOT_BLOCKS >> m;
			tf.format = RD::DATA_FORMAT_R32G32B32A32_UINT;
			tf.usage_bits = RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_CAN_COPY_FROM_BIT;
			for (int a = 0; a < COMPACT_ATLASES; a++) {
				const int layer = BLOCK_TABLE[1][a][0];
				lane.bc_out[m][a] = p_rd->texture_create(tf, RD::TextureView());
				RD::Uniform src;
				src.uniform_type = RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE;
				src.binding = 0;
				src.append_id(ds_sampler);
				src.append_id(m ? lane.half[layer] : lane.scratch[layer]);
				RD::Uniform dst;
				dst.uniform_type = RD::UNIFORM_TYPE_IMAGE;
				dst.binding = 1;
				dst.append_id(lane.bc_out[m][a]);
				lane.pb_set[m][a] = p_rd->uniform_set_create(Vector<RD::Uniform>{ src, dst }, pb_shader[BLOCK_TABLE[1][a][3] == BLOCK_PAIR], 0);
			}
		}
	}
	return true;
}

void TerrainVirtualTextureGPU::_phone_blocks_pages(RenderingDevice *p_rd, int p_count, const Vector3 *p_to) {
	RD::ComputeListID cl = p_rd->compute_list_begin();
	_half_mips(p_rd, cl, p_count);
	p_rd->compute_list_add_barrier(cl);
	for (int kind : { BLOCK_COLOR, BLOCK_PAIR }) {
		p_rd->compute_list_bind_compute_pipeline(cl, pb_pipeline[kind]);
		for (int k = 0; k < p_count; k++) {
			for (int m = 0; m < 2; m++) {
				const int groups = ((SLOT_BLOCKS >> m) + 7) / 8;
				for (int a = 0; a < COMPACT_ATLASES; a++) {
					if (BLOCK_TABLE[1][a][3] != kind) {
						continue;
					}
					p_rd->compute_list_bind_uniform_set(cl, lanes[k].pb_set[m][a], 0);
					const uint32_t push[4] = { uint32_t(BLOCK_TABLE[1][a][1]), 0, 0, 0 };
					p_rd->compute_list_set_push_constant(cl, push, sizeof(push));
					p_rd->compute_list_dispatch(cl, groups, groups, 1);
				}
			}
		}
	}
	p_rd->compute_list_end();
	for (int a = 0; a < COMPACT_ATLASES; a++) {
		_copy_pages(p_rd, a, p_count, p_to, SLOT_BLOCKS, [&](int p_lane, int p_mip) { return lanes[p_lane].bc_out[p_mip][a]; });
	}
}

bool TerrainVirtualTextureGPU::_bc_init(RenderingDevice *p_rd) {
	const int(*table)[4] = BLOCK_TABLE[compact];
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
	LocalVector<float> matches;
	matches.resize(256 * 4);
	for (int i = 0; i < 256; i++) {
		matches[i * 2 + 0] = float(stb__OMatch5[i][0]);
		matches[i * 2 + 1] = float(stb__OMatch5[i][1]);
		matches[512 + i * 2 + 0] = float(stb__OMatch6[i][0]);
		matches[512 + i * 2 + 1] = float(stb__OMatch6[i][1]);
	}
	bc_table = p_rd->storage_buffer_create(matches.size() * sizeof(float), Span<float>(matches).reinterpret<uint8_t>());
	RD::SamplerState ss;
	ss.mag_filter = RD::SAMPLER_FILTER_NEAREST;
	ss.min_filter = RD::SAMPLER_FILTER_NEAREST;
	ss.repeat_u = RD::SAMPLER_REPEAT_MODE_CLAMP_TO_EDGE;
	ss.repeat_v = RD::SAMPLER_REPEAT_MODE_CLAMP_TO_EDGE;
	bc_sampler = p_rd->sampler_create(ss);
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
	for (int k = 0; k < lane_count; k++) {
		Lane &lane = lanes[k];
		for (int m = 0; m < 2; m++) {
			RD::TextureFormat tf;
			tf.texture_type = RD::TEXTURE_TYPE_2D;
			tf.width = SLOT_BLOCKS >> m;
			tf.height = SLOT_BLOCKS >> m;
			tf.format = RD::DATA_FORMAT_R32G32_UINT;
			// Copy-from: the relief's BC4 blocks go to its atlas straight from their tmp.
			tf.usage_bits = RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_CAN_COPY_FROM_BIT;
			// Each atlas its own blocks and output (a few KB each), so a page's whole compression is one compute list
			// with one barrier, not 21 lists in series a mip.
			for (int a = 0; a < _atlases(); a++) {
				for (int i = 0; i < 2; i++) {
					lane.bc_tmp[m][a][i] = p_rd->texture_create(tf, RD::TextureView());
				}
			}
			RD::TextureFormat of = tf;
			of.format = RD::DATA_FORMAT_R32G32B32A32_UINT;
			of.usage_bits = RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_CAN_COPY_FROM_BIT;
			for (int a = 0; a < _atlases(); a++) {
				lane.bc_out[m][a] = p_rd->texture_create(of, RD::TextureView());
			}
		}

		{
			RD::Uniform table_u;
			table_u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
			table_u.binding = 2;
			table_u.append_id(bc_table);
			for (int m = 0; m < 2; m++) {
				for (int a = 0; a < _atlases(); a++) {
					if (table[a][3] == BLOCK_COLOR) {
						lane.bc_set_bc1[m][a] = p_rd->uniform_set_create(Vector<RD::Uniform>{ sampled(0, m ? lane.half[table[a][0]] : lane.scratch[table[a][0]]), image(1, lane.bc_tmp[m][a][0]), table_u }, bc_shader[0], 0);
					}
				}
			}
		}
		for (int m = 0; m < 2; m++) {
			for (int a = 0; a < _atlases(); a++) {
				const int layer = table[a][0];
				for (int j = 0; j < 2; j++) {
					lane.bc_set_bc4[m][a][j] = p_rd->uniform_set_create(Vector<RD::Uniform>{ sampled(0, m ? lane.half[layer] : lane.scratch[layer]), image(1, lane.bc_tmp[m][a][j]) }, bc_shader[1], 0);
				}
				if (table[a][3] == BLOCK_SINGLE) {
					continue; // no stitch
				}
				// The stitch writes its first input's 8 bytes first: BC3 is the alpha block (tmp 1) then the colour's
				// (tmp 0); BC5 red (tmp 0) then green (tmp 1).
				const int first = table[a][3] == BLOCK_COLOR ? 1 : 0;
				lane.bc_set_stitch[m][a] = p_rd->uniform_set_create(Vector<RD::Uniform>{ sampled(0, lane.bc_tmp[m][a][first]), sampled(1, lane.bc_tmp[m][a][1 - first]), image(2, lane.bc_out[m][a]) }, bc_shader[2], 0);
			}
		}
	}
	return true;
}

void TerrainVirtualTextureGPU::_bc_pages(RenderingDevice *p_rd, int p_count, const Vector3 *p_to) {
	struct Push {
		uint32_t value;
		uint32_t padding[3];
	};
	// One compute list for the lanes: the second mips' box average, then both mips' BC1/BC4 blocks of every atlas
	// (independent: each atlas has its own blocks), then the stitches; then a copy per atlas and mip. Before, every
	// dispatch was its own list in series (about 45 a page): Nsight showed them as hundreds of unlabelled tiny
	// dispatches with a barrier each.
	const int(*table)[4] = BLOCK_TABLE[compact];
	RD::ComputeListID cl = p_rd->compute_list_begin();
	_half_mips(p_rd, cl, p_count);
	p_rd->compute_list_add_barrier(cl);
	p_rd->compute_list_bind_compute_pipeline(cl, bc_pipeline[0]);
	for (int k = 0; k < p_count; k++) {
		for (int m = 0; m < 2; m++) {
			const int groups8 = ((SLOT_BLOCKS >> m) + 7) / 8;
			const Push push = { 2, { 0, 0, 0 } }; // refinement passes, as the importer
			for (int a = 0; a < _atlases(); a++) {
				if (table[a][3] != BLOCK_COLOR) {
					continue;
				}
				p_rd->compute_list_bind_uniform_set(cl, lanes[k].bc_set_bc1[m][a], 0);
				p_rd->compute_list_set_push_constant(cl, &push, sizeof(Push));
				p_rd->compute_list_dispatch(cl, groups8, groups8, 1);
			}
		}
	}
	p_rd->compute_list_bind_compute_pipeline(cl, bc_pipeline[1]);
	for (int k = 0; k < p_count; k++) {
		for (int m = 0; m < 2; m++) {
			const int groups4 = ((SLOT_BLOCKS >> m) + 3) / 4;
			for (int a = 0; a < _atlases(); a++) {
				// A colour atlas: BC4 alpha of its fourth channel into tmp 1 (BC1 colour went to tmp 0); the pairs two BC4 channels.
				for (int j = table[a][3] == BLOCK_COLOR ? 1 : 0; j < (table[a][3] == BLOCK_SINGLE ? 1 : 2); j++) {
					p_rd->compute_list_bind_uniform_set(cl, lanes[k].bc_set_bc4[m][a][j], 0);
					const Push push = { uint32_t(table[a][1 + j]), { 0, 0, 0 } };
					p_rd->compute_list_set_push_constant(cl, &push, sizeof(Push));
					p_rd->compute_list_dispatch(cl, 1, groups4, groups4);
				}
			}
		}
	}
	p_rd->compute_list_add_barrier(cl);
	p_rd->compute_list_bind_compute_pipeline(cl, bc_pipeline[2]);
	for (int k = 0; k < p_count; k++) {
		for (int m = 0; m < 2; m++) {
			const int groups8 = ((SLOT_BLOCKS >> m) + 7) / 8;
			for (int a = 0; a < _atlases(); a++) {
				if (table[a][3] == BLOCK_SINGLE) {
					continue;
				}
				p_rd->compute_list_bind_uniform_set(cl, lanes[k].bc_set_stitch[m][a], 0);
				p_rd->compute_list_dispatch(cl, groups8, groups8, 1);
			}
		}
	}
	p_rd->compute_list_end();
	// A block per texel in, 4 x 4 texels per block out (a size-compatible copy).
	for (int a = 0; a < _atlases(); a++) {
		_copy_pages(p_rd, a, p_count, p_to, SLOT_BLOCKS, [&](int p_lane, int p_mip) { return table[a][3] == BLOCK_SINGLE ? lanes[p_lane].bc_tmp[p_mip][a][0] : lanes[p_lane].bc_out[p_mip][a]; });
	}
}

void TerrainVirtualTextureGPU::_bc_free(RenderingDevice *p_rd) {
	// Uniform sets go with the resources they bind.
	for (Lane &lane : lanes) {
		for (int m = 0; m < 2; m++) {
			for (int a = 0; a < ATLASES; a++) {
				for (RID *r : { &lane.bc_tmp[m][a][0], &lane.bc_tmp[m][a][1], &lane.bc_out[m][a] }) {
					if (r->is_valid()) {
						p_rd->free_rid(*r);
					}
					*r = RID();
				}
				lane.bc_set_bc1[m][a] = RID();
				lane.bc_set_bc4[m][a][0] = lane.bc_set_bc4[m][a][1] = RID();
				lane.bc_set_stitch[m][a] = RID();
			}
			for (int a = 0; a < COMPACT_ATLASES; a++) {
				lane.pb_set[m][a] = RID();
			}
		}
	}
	// The pipelines go with their shaders.
	RID *rids[] = { &bc_table, &bc_sampler, &bc_shader[0], &bc_shader[1], &bc_shader[2], &pb_shader[0], &pb_shader[1] };
	for (RID *r : rids) {
		if (r->is_valid()) {
			p_rd->free_rid(*r);
		}
		*r = RID();
	}
	for (int i = 0; i < 3; i++) {
		bc_pipeline[i] = RID();
	}
	for (int i = 0; i < 2; i++) {
		pb_pipeline[i] = RID();
	}
	phone_blocks = false;
}

// The second mip: each layer's 2x2 box average into a half-size image (texelFetch: the slot's own texels only).
static const char *downsample_shader_glsl = R"(
#[compute]

#version 450

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

layout(set = 0, binding = 0) uniform sampler2D src;
layout(set = 0, binding = 1, rgba8) uniform restrict writeonly image2D dst;

void main() {
	ivec2 p = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(p, imageSize(dst)))) {
		return;
	}
	ivec2 q = p * 2;
	vec4 v = texelFetch(src, q, 0) + texelFetch(src, q + ivec2(1, 0), 0) + texelFetch(src, q + ivec2(0, 1), 0) + texelFetch(src, q + ivec2(1, 1), 0);
	imageStore(dst, p, v * 0.25);
}
)";

// The relief (the bake's fifth output, R32F metres) packed into an RGBA8 page layer: .r = metres / range + 0.5, the
// rest 0 (unbaked texels hold 0 metres: the clear).
static const char *relief_pack_shader_glsl = R"(
#[compute]

#version 450

#define RELIEF_INV_RANGE (1.0 / RELIEF_RANGE_M)

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

layout(set = 0, binding = 0) uniform sampler2D src;
layout(set = 0, binding = 1, rgba8) uniform restrict writeonly image2D dst;

void main() {
	ivec2 p = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(p, imageSize(dst)))) {
		return;
	}
	float m = texelFetch(src, p, 0).r;
	imageStore(dst, p, vec4(clamp(m * RELIEF_INV_RANGE + 0.5, 0.0, 1.0), 0.0, 0.0, 0.0));
}
)";

bool TerrainVirtualTextureGPU::_downsample_init(RenderingDevice *p_rd) {
	Ref<RDShaderFile> file;
	file.instantiate();
	if (file->parse_versions_from_text(downsample_shader_glsl) != OK) {
		file->print_errors("Terrain virtual texture: downsample shader");
		return false;
	}
	ds_shader = p_rd->shader_create_from_spirv(file->get_spirv_stages());
	ERR_FAIL_COND_V(ds_shader.is_null(), false);
	ds_pipeline = p_rd->compute_pipeline_create(ds_shader);
	RD::SamplerState ss;
	ss.mag_filter = RD::SAMPLER_FILTER_NEAREST;
	ss.min_filter = RD::SAMPLER_FILTER_NEAREST;
	RD::TextureFormat tf;
	tf.texture_type = RD::TEXTURE_TYPE_2D;
	tf.format = RD::DATA_FORMAT_R8G8B8A8_UNORM;
	tf.width = SLOT / 2;
	tf.height = SLOT / 2;
	tf.usage_bits = RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_CAN_COPY_FROM_BIT;
	ds_sampler = p_rd->sampler_create(ss);
	for (int k = 0; k < lane_count; k++) {
		Lane &lane = lanes[k];
		for (int i = 0; i < PAGE_LAYERS; i++) {
			lane.half[i] = p_rd->texture_create(tf, RD::TextureView());
			RD::Uniform us;
			us.uniform_type = RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE;
			us.binding = 0;
			us.append_id(ds_sampler);
			us.append_id(lane.scratch[i]);
			RD::Uniform ui;
			ui.uniform_type = RD::UNIFORM_TYPE_IMAGE;
			ui.binding = 1;
			ui.append_id(lane.half[i]);
			lane.ds_set[i] = p_rd->uniform_set_create(Vector<RD::Uniform>{ us, ui }, ds_shader, 0);
		}
	}
	Ref<RDShaderFile> pk_file;
	pk_file.instantiate();
	const String pk_source = String(relief_pack_shader_glsl).replace("RELIEF_RANGE_M", rtos(RELIEF_RANGE));
	if (pk_file->parse_versions_from_text(pk_source) != OK) {
		pk_file->print_errors("Terrain virtual texture: relief pack shader");
		return false;
	}
	pk_shader = p_rd->shader_create_from_spirv(pk_file->get_spirv_stages());
	ERR_FAIL_COND_V(pk_shader.is_null(), false);
	pk_pipeline = p_rd->compute_pipeline_create(pk_shader);
	for (int k = 0; k < lane_count; k++) {
		Lane &lane = lanes[k];
		RD::Uniform ps;
		ps.uniform_type = RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE;
		ps.binding = 0;
		ps.append_id(ds_sampler);
		ps.append_id(lane.scratch_depth);
		RD::Uniform pi;
		pi.uniform_type = RD::UNIFORM_TYPE_IMAGE;
		pi.binding = 1;
		pi.append_id(lane.scratch[RELIEF_LAYER]);
		lane.pk_set = p_rd->uniform_set_create(Vector<RD::Uniform>{ ps, pi }, pk_shader, 0);
	}
	return true;
}

void TerrainVirtualTextureGPU::_relief_pack(RenderingDevice *p_rd, int64_t p_list, int p_count) {
	p_rd->compute_list_bind_compute_pipeline(p_list, pk_pipeline);
	const int g = (SLOT + 7) / 8;
	for (int k = 0; k < p_count; k++) {
		p_rd->compute_list_bind_uniform_set(p_list, lanes[k].pk_set, 0);
		p_rd->compute_list_dispatch(p_list, g, g, 1);
	}
	p_rd->compute_list_add_barrier(p_list);
}

void TerrainVirtualTextureGPU::_downsample_free(RenderingDevice *p_rd) {
	if (pk_shader.is_valid()) {
		p_rd->free_rid(pk_shader); // its pipeline and set with it
	}
	pk_shader = pk_pipeline = RID();
	for (Lane &lane : lanes) {
		lane.pk_set = RID();
		for (int i = 0; i < PAGE_LAYERS; i++) {
			if (lane.half[i].is_valid()) {
				p_rd->free_rid(lane.half[i]);
			}
			lane.half[i] = RID();
			lane.ds_set[i] = RID();
		}
	}
	RID *rids[] = { &ds_sampler, &ds_shader };
	for (RID *r : rids) {
		if (r->is_valid()) {
			p_rd->free_rid(*r);
		}
		*r = RID();
	}
	ds_pipeline = RID();
}

void TerrainVirtualTexture::invalidate(const Rect2 &p_rect) {
	walk_finish(); // it reads which pages are baked
	for (KeyValue<uint64_t, int> &kv : resident) {
		if (_page_plan(kv.key).intersects(p_rect)) {
			slots[kv.value].baked = false;
			if (_key_side(kv.key) >= 0) {
				side_dirty = true;
			} else {
				level_dirty[_key_level(kv.key)] = true;
			}
		}
	}
}

// The landscape's mesh under p_rect changed (a level of detail switched, a chunk or tile drawn anew) by up to p_change
// metres. A page holds the surface as it was drawn when baked: a side page's depth, the relief's wrapped height and
// every page's normals. Pages whose texel is finer than twice the change bake again; for coarser ones the change is
// under half a texel. They read as they were until then (a side page or relief pixel whose depth no longer matches
// takes the blend per pixel meanwhile).
void TerrainVirtualTexture::invalidate_geometry(const Rect2 &p_rect, real_t p_change) {
	for (KeyValue<uint64_t, int> &kv : resident) {
		if (_texel(_key_level(kv.key)) < 2.0 * p_change && _page_plan(kv.key).intersects(p_rect)) {
			slots[kv.value].stale = true;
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

void TerrainVirtualTextureGPU::sun_read(Ref<TerrainVirtualTextureGPU> p_self, RID p_scenario) {
	const Vector3 s = RSG::scene->scenario_get_sun_direction(p_scenario);
	MutexLock lock(sun_mutex);
	sun_seen = s;
}

Vector3 TerrainVirtualTextureGPU::get_sun() {
	MutexLock lock(sun_mutex);
	return sun_seen;
}

// The sun the pages' ledge horizons are baked for (terrain_vt_sun): once it has turned half a degree the pages with steep
// ground bake again within the budget, read as they were until then, and the next step waits for them. A still sun
// costs nothing. The pixels march the relief themselves until every page they read has a horizon.
void TerrainVirtualTexture::_sun_update(RID p_scenario) {
	Vector3 s;
	if (ledge_shadow) {
		RS::get_singleton()->call_on_render_thread(callable_mp(gpu.ptr(), &TerrainVirtualTextureGPU::sun_read).bind(gpu, p_scenario));
		s = gpu->get_sun();
	}
	if (s.is_zero_approx()) {
		sun_baked = Vector3();
		sun_marked = true;
		sun_ready = false;
	} else if (!sun_marked) {
		if (frame >= sun_frame + 2) { // the shader has it by the bakes from now on
			sun_marked = true;
			LocalVector<uint64_t> gone;
			for (const KeyValue<uint64_t, int> &kv : resident) {
				Slot &slot = slots[kv.value];
				const float steep = _key_side(kv.key) >= 0 ? 1.0f : _max_tan(_page_plan(kv.key));
				if (steep >= 0.0f && steep < 0.7f) {
					continue; // no bank or cliff relief under 35 degrees
				}
				slot.stale = true;
				if (!sun_ready && slot.used + 1 < frame) {
					gone.push_back(kv.key); // baked without any horizon and not wanted now: not kept for later
				}
			}
			for (uint64_t k : gone) {
				const int i = resident[k];
				if (_key_side(k) >= 0) {
					side_dirty = true;
				} else {
					level_dirty[_key_level(k)] = true;
				}
				levels_dirty = true;
				resident.erase(k);
				slots[i] = Slot();
				free_slots.push_back(i);
			}
		}
	} else if (sun_baked.is_zero_approx() || (stale_wanted == 0 && sun_baked.cross(s).length() > SUN_STEP)) {
		sun_baked = s;
		sun_frame = frame;
		sun_marked = false;
	} else if (stale_wanted == 0 && frame > sun_frame + 3) {
		sun_ready = true;
	}
	const Vector4 sun(sun_baked.x, sun_baked.y, sun_baked.z, sun_ready ? 1.0 : 0.0);
	if (sun != published_sun) {
		published_sun = sun;
		RS::get_singleton()->global_shader_parameter_set("terrain_vt_sun", sun);
	}
}

void TerrainVirtualTextureGPU::release(Ref<TerrainVirtualTextureGPU> p_self) {
	RenderingDevice *rd = RenderingDevice::get_singleton();
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!created.is_set() || !rd || !rs) {
		return;
	}
	rs->global_shader_parameter_set("terrain_vt_params", Vector4());
	// The globals let go of the textures before they are freed (the shader then binds its defaults).
	for (int i = 0; i < ATLASES; i++) {
		rs->global_shader_parameter_set(StringName("terrain_vt_atlas" + itos(i)), RID());
	}
	rs->global_shader_parameter_set("terrain_vt_indirection", RID());
	rs->global_shader_parameter_set("terrain_vt_levels", RID());
	rs->global_shader_parameter_set("terrain_vt_side_hash", RID());
	// The framebuffers first: freeing their attachments frees them with them.
	for (Lane &lane : lanes) {
		if (lane.fb.is_valid() && rd->framebuffer_is_valid(lane.fb)) {
			rd->free_rid(lane.fb);
		}
	}
	_bc_free(rd);
	_downsample_free(rd);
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
	for (int k = 0; k < lane_count; k++) {
		for (RID scratch : lanes[k].scratch) {
			rd->free_rid(scratch);
		}
		rd->free_rid(lanes[k].scratch_depth);
		rd->free_rid(lanes[k].depth);
		lanes[k] = Lane();
	}
	rs->free_rid(tex_indirection);
	rs->free_rid(tex_levels);
	if (tex_side_hash.is_valid()) {
		rs->free_rid(tex_side_hash);
	}
	if (rd_side_hash.is_valid()) {
		rd->free_rid(rd_side_hash);
	}
	tex_side_hash = rd_side_hash = RID();
	rd->free_rid(rd_indirection);
	rd->free_rid(rd_levels);
	tex_indirection = tex_levels = RID();
	rd_indirection = rd_levels = RID();
	created.clear();
}

void TerrainVirtualTexture::clear() {
	walk_finish();
	walk.valid = false;
	requests.clear();
	asks_ready = false;
	slots.clear();
	free_slots.clear();
	resident.clear();
	world = AABB();
	ready = false;
	bake_ready = false;
	side_dirty = true;
	published_ready = false;
	published_params2 = Vector4();
	sun_baked = Vector3();
	sun_marked = true;
	sun_ready = false;
	sun_start = frame;
	stale_wanted = 0;
	if (RenderingServer::get_singleton()) {
		RenderingServer::get_singleton()->call_on_render_thread(callable_mp(gpu.ptr(), &TerrainVirtualTextureGPU::release).bind(gpu));
	}
}

void TerrainVirtualTexture::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_resident_count"), &TerrainVirtualTexture::get_resident_count);
	ClassDB::bind_method(D_METHOD("get_level_count"), &TerrainVirtualTexture::get_level_count);
	ClassDB::bind_method(D_METHOD("is_ready"), &TerrainVirtualTexture::is_ready);
	ClassDB::bind_method(D_METHOD("get_baked_last_frame"), &TerrainVirtualTexture::get_baked_last_frame);
	ClassDB::bind_method(D_METHOD("get_wanted_count"), &TerrainVirtualTexture::get_wanted_count);
	ClassDB::bind_method(D_METHOD("get_capacity"), &TerrainVirtualTexture::get_capacity);
	ClassDB::bind_method(D_METHOD("get_page_format"), &TerrainVirtualTexture::get_page_format);
	ClassDB::bind_method(D_METHOD("get_feedback_held_share"), &TerrainVirtualTexture::get_feedback_held_share);
	ClassDB::bind_method(D_METHOD("get_feedback_count"), &TerrainVirtualTexture::get_feedback_count);
	ClassDB::bind_method(D_METHOD("set_feedback", "feedback"), &TerrainVirtualTexture::set_feedback);
	ClassDB::bind_method(D_METHOD("is_feedback"), &TerrainVirtualTexture::is_feedback);
	ClassDB::bind_method(D_METHOD("invalidate", "rect"), &TerrainVirtualTexture::invalidate);
	ClassDB::bind_method(D_METHOD("invalidate_all"), &TerrainVirtualTexture::invalidate_all);
}

TerrainVirtualTexture::~TerrainVirtualTexture() {
	walk_finish();
	if (RenderingServer::get_singleton()) {
		// After what is queued, on the render thread, which holds the last reference then.
		RenderingServer::get_singleton()->call_on_render_thread(callable_mp(gpu.ptr(), &TerrainVirtualTextureGPU::release).bind(gpu));
	}
}
