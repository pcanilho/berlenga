/**************************************************************************/
/*  landscape_3d_edits.cpp                                                */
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

// Landscape3D's run-time height edits (docs/ideas/landscape-runtime-edits.md): craters, trenches and earthworks as a
// sparse layer over the grid, applied between worker batches to the chunks they touch only.

#include "landscape_3d.h"

#include "terrain_climate.h"
#include "terrain_generator_3d.h"

#include "core/io/compression.h"
#include "core/os/os.h"
#include "servers/physics_3d/physics_server_3d.h"

#include "modules/world/world_contracts.h"

namespace {
// The paged grid's heights are whole 1/256 m steps (landscape_3d.cpp's ls_height_q).
inline float ls_edit_q(float p_h) {
	return Math::is_nan(p_h) ? 0.0f : float(Math::round(double(p_h) * 256.0)) / 256.0f;
}

constexpr uint32_t EDIT_MAGIC = 0x3145534c; // "LSE1"
constexpr int EDIT_VERSION = 1;

// Bilinear sample of an image's channel over p_rect (cell-centred), at a world x z. False outside the rect or where a
// corner the point leans on (weight over 0) is NaN.
struct EditSampler {
	const float *data = nullptr;
	int w = 0, h = 0, channels = 1;
	Rect2 rect;
	Vector2 cell;
	bool open(const Ref<Image> &p_img, const Rect2 &p_rect) {
		if (p_img.is_null() || p_img->is_empty()) {
			return false;
		}
		w = p_img->get_width();
		h = p_img->get_height();
		channels = p_img->get_format() == Image::FORMAT_RGF ? 2 : 1;
		data = reinterpret_cast<const float *>(p_img->ptr());
		rect = p_rect;
		cell = Vector2(p_rect.size.x / w, p_rect.size.y / h);
		return w > 0 && h > 0 && cell.x > 0.0 && cell.y > 0.0;
	}
	bool sample(real_t p_x, real_t p_z, int p_channel, float &r_v) const {
		const real_t u = (p_x - rect.position.x) / cell.x - 0.5, v = (p_z - rect.position.y) / cell.y - 0.5;
		if (u < -0.5 - 1e-6 || v < -0.5 - 1e-6 || u > w - 0.5 + 1e-6 || v > h - 0.5 + 1e-6) {
			return false;
		}
		const real_t cu = CLAMP(u, real_t(0.0), real_t(w - 1)), cv = CLAMP(v, real_t(0.0), real_t(h - 1));
		const int x0 = MIN(int(Math::floor(cu)), w - 1), z0 = MIN(int(Math::floor(cv)), h - 1);
		const int x1 = MIN(x0 + 1, w - 1), z1 = MIN(z0 + 1, h - 1);
		const float fx = float(cu - x0), fz = float(cv - z0);
		const int xs[4] = { x0, x1, x0, x1 }, zs[4] = { z0, z0, z1, z1 };
		const float ws[4] = { (1.0f - fx) * (1.0f - fz), fx * (1.0f - fz), (1.0f - fx) * fz, fx * fz };
		float sum = 0.0f, wsum = 0.0f;
		for (int k = 0; k < 4; k++) {
			if (ws[k] <= 1e-6f) {
				continue;
			}
			const float s = data[(size_t(zs[k]) * w + xs[k]) * channels + p_channel];
			if (Math::is_nan(s)) {
				return false;
			}
			sum += s * ws[k];
			wsum += ws[k];
		}
		if (wsum <= 0.0f) {
			return false;
		}
		r_v = sum / wsum;
		return true;
	}
};
} // namespace

/* The layer */

float Landscape3D::_edit_point(int p_x, int p_z) const {
	if (edit_tiles.is_empty()) {
		return 0.0f;
	}
	const int x = CLAMP(p_x, 0, MAX(vw - 1, 0)), z = CLAMP(p_z, 0, MAX(vh - 1, 0));
	if (!edit_points.has_point(Vector2i(x, z))) {
		return 0.0f;
	}
	const EditTile *t = edit_tiles.getptr(Vector2i(x / EDIT_TILE, z / EDIT_TILE));
	return t ? t->offset[(z % EDIT_TILE) * EDIT_TILE + x % EDIT_TILE] : 0.0f;
}

// How far an edit turned a grid point's soil over (its disturbed mark, 0 to 1).
float Landscape3D::_edit_loose(int p_x, int p_z) const {
	if (edit_tiles.is_empty()) {
		return 0.0f;
	}
	const int x = CLAMP(p_x, 0, MAX(vw - 1, 0)), z = CLAMP(p_z, 0, MAX(vh - 1, 0));
	if (!edit_points.has_point(Vector2i(x, z))) {
		return 0.0f;
	}
	const EditTile *t = edit_tiles.getptr(Vector2i(x / EDIT_TILE, z / EDIT_TILE));
	return t ? t->disturbed[(z % EDIT_TILE) * EDIT_TILE + x % EDIT_TILE] / 255.0f : 0.0f;
}

float Landscape3D::_edit_at_local(real_t p_fx, real_t p_fz) const {
	if (edit_tiles.is_empty()) {
		return 0.0f;
	}
	const int ix = int(Math::floor(p_fx)), iz = int(Math::floor(p_fz));
	if (ix + 1 < edit_points.position.x || iz + 1 < edit_points.position.y || ix > edit_points.get_end().x || iz > edit_points.get_end().y) {
		return 0.0f;
	}
	const float u = float(p_fx - ix), v = float(p_fz - iz);
	return Math::lerp(Math::lerp(_edit_point(ix, iz), _edit_point(ix + 1, iz), u), Math::lerp(_edit_point(ix, iz + 1), _edit_point(ix + 1, iz + 1), u), v);
}

Vector2 Landscape3D::_marks_at_local(real_t p_fx, real_t p_fz) const {
	if (edit_tiles.is_empty()) {
		return Vector2();
	}
	const int ix = int(Math::floor(p_fx)), iz = int(Math::floor(p_fz));
	if (ix + 1 < edit_points.position.x || iz + 1 < edit_points.position.y || ix > edit_points.get_end().x || iz > edit_points.get_end().y) {
		return Vector2();
	}
	auto at = [&](int p_x, int p_z) {
		const int x = CLAMP(p_x, 0, MAX(vw - 1, 0)), z = CLAMP(p_z, 0, MAX(vh - 1, 0));
		const EditTile *t = edit_points.has_point(Vector2i(x, z)) ? edit_tiles.getptr(Vector2i(x / EDIT_TILE, z / EDIT_TILE)) : nullptr;
		if (!t) {
			return Vector2();
		}
		const int i = (z % EDIT_TILE) * EDIT_TILE + x % EDIT_TILE;
		return Vector2(t->disturbed[i], t->scorch[i]) / 255.0f;
	};
	const real_t u = p_fx - ix, v = p_fz - iz;
	return at(ix, iz).lerp(at(ix + 1, iz), u).lerp(at(ix, iz + 1).lerp(at(ix + 1, iz + 1), u), v);
}

void Landscape3D::_add_edits(int p_gx0, int p_gz0, int p_step, int p_nx, int p_nz, float *p_buf, int p_stride) const {
	if (edit_tiles.is_empty() || vw < 1 || vh < 1) {
		return;
	}
	const Vector2i e0 = edit_points.position, e1 = edit_points.get_end();
	for (int j = 0; j < p_nz; j++) {
		const int z = MIN(p_gz0 + j * p_step, vh - 1);
		if (z < e0.y || z >= e1.y) {
			continue;
		}
		const int tz = z / EDIT_TILE, lz = (z % EDIT_TILE) * EDIT_TILE;
		int last_tx = -1;
		const EditTile *t = nullptr;
		float *row = p_buf + size_t(j) * p_stride;
		for (int i = 0; i < p_nx; i++) {
			const int x = MIN(p_gx0 + i * p_step, vw - 1);
			if (x < e0.x || x >= e1.x) {
				continue;
			}
			const int tx = x / EDIT_TILE;
			if (tx != last_tx) {
				t = edit_tiles.getptr(Vector2i(tx, tz));
				last_tx = tx;
			}
			if (t) {
				row[i] += t->offset[lz + x % EDIT_TILE];
			}
		}
	}
}

// The source's height at a valid grid point as the grid holds it without the edits: from the grid where it holds the
// point exactly (the full grid, a page, the 4 m grid's own points), else from the streaming generator as a page reads
// it (landscape_3d.cpp, _read_page).
float Landscape3D::_source_point(int p_x, int p_z, float p_offset) const {
	const TerrainGenerator3D *gen = _stream_generator();
	const int q = chunk_quads;
	if (!paged && !heights.is_empty()) {
		const int cx = MIN(p_x / q, cw - 1), cz = MIN(p_z / q, ch - 1);
		if (!gen || chunks[cz * cw + cx].fine) {
			return heights[size_t(p_z) * gw + p_x] - p_offset;
		}
	}
	if (paged) {
		const int row = q + 1;
		for (int dz = 0; dz <= 1; dz++) {
			for (int dx = 0; dx <= 1; dx++) {
				const int cx = p_x / q - dx, cz = p_z / q - dz;
				if (cx < 0 || cz < 0 || cx >= cw || cz >= ch || p_x - cx * q > q || p_z - cz * q > q) {
					continue;
				}
				const Chunk &c = chunks[cz * cw + cx];
				if (!c.page.is_empty()) {
					return c.page[(p_z - cz * q) * row + p_x - cx * q] - p_offset;
				}
			}
		}
		if ((p_x & 3) == 0 && (p_z & 3) == 0) {
			return coarse[size_t(p_z >> 2) * cgw + (p_x >> 2)] - p_offset;
		}
	}
	if (!gen) {
		return 0.0f;
	}
	const int far = gen->is_tile_erosion_lazy() && spacing >= 2.0 * gen->get_tile_erosion_spacing() ? 1 : 0;
	TerrainGenerator3D::far_reads += far;
	const float h = gen->get_height(Vector3(origin.x + p_x * spacing, 0.0, origin.y + p_z * spacing));
	TerrainGenerator3D::far_reads -= far;
	return paged ? ls_edit_q(h) : (Math::is_nan(h) ? 0.0f : h);
}

// A valid point's offset changed by p_diff: every copy of it in the grid (the full grid, the 4 m grid, each page over
// it), and the points past the valid ones that repeat it.
void Landscape3D::_patch_point(int p_x, int p_z, float p_diff) {
	const int q = chunk_quads, row = q + 1;
	const int xe = p_x == vw - 1 ? gw - 1 : p_x, ze = p_z == vh - 1 ? gh - 1 : p_z;
	for (int z = p_z; z <= ze; z++) {
		for (int x = p_x; x <= xe; x++) {
			if (!paged) {
				heights[size_t(z) * gw + x] += p_diff;
				continue;
			}
			if ((x & 3) == 0 && (z & 3) == 0) {
				coarse[size_t(z >> 2) * cgw + (x >> 2)] += p_diff;
			}
			for (int dz = 0; dz <= 1; dz++) {
				for (int dx = 0; dx <= 1; dx++) {
					const int cx = x / q - dx, cz = z / q - dz;
					if (cx < 0 || cz < 0 || cx >= cw || cz >= ch || x - cx * q > q || z - cz * q > q) {
						continue;
					}
					Chunk &c = chunks[cz * cw + cx];
					if (!c.page.is_empty()) {
						c.page[(z - cz * q) * row + x - cx * q] += p_diff;
					}
				}
			}
		}
	}
}

/* Requests */

void Landscape3D::edit_heights(const Rect2 &p_rect, const Ref<Image> &p_heights, EditMode p_mode, real_t p_weight, const Ref<Image> &p_marks, uint32_t p_clear, real_t p_clear_above) {
	ERR_FAIL_COND_MSG(!p_rect.has_area(), "Landscape3D.edit_heights: the rect has no area.");
	ERR_FAIL_COND_MSG(p_heights.is_null() && p_marks.is_null(), "Landscape3D.edit_heights: give heights, marks or both.");
	EditRequest req;
	req.rect = p_rect.abs();
	req.mode = p_mode;
	req.weight = CLAMP(p_weight, real_t(0.0), real_t(1.0));
	req.clear = p_clear;
	req.clear_above = MAX(p_clear_above, real_t(0.0));
	// Copies, as float images: the caller may change its own before the edit is applied.
	if (p_heights.is_valid() && !p_heights->is_empty()) {
		Ref<Image> h = p_heights->duplicate();
		if (h->is_compressed()) {
			h->decompress();
		}
		const Image::Format f = h->get_format();
		const bool has_g = f == Image::FORMAT_RGF || f == Image::FORMAT_RGBF || f == Image::FORMAT_RGBAF || f == Image::FORMAT_RGH || f == Image::FORMAT_RGBH || f == Image::FORMAT_RGBAH;
		req.weighted = has_g;
		h->convert(has_g ? Image::FORMAT_RGF : Image::FORMAT_RF);
		req.heights = h;
	}
	if (p_marks.is_valid() && !p_marks->is_empty()) {
		Ref<Image> m = p_marks->duplicate();
		if (m->is_compressed()) {
			m->decompress();
		}
		m->convert(Image::FORMAT_RGF);
		req.marks = m;
	}
	edit_queue.push_back(req);
	if (_edits_safe()) {
		_apply_edits();
	}
}

void Landscape3D::flush_edits() {
	if (edit_queue.is_empty() || chunks.is_empty()) {
		return;
	}
	_apply_edits();
}

// The surface burst crater of Glasstone and Dolan (1977, "The Effects of Nuclear Weapons", 6.70 to 6.75; the shape
// scales by size, and dry soil's ratios fit small charges): a paraboloid bowl of apparent radius Ra and depth Da
// (dry soil Da = 0.5 Ra); the lip's crest at 1.25 Ra, 0.25 Da over the ground, reached from the bowl's wall slope
// (2 Da / Ra) by a cubic that flattens at the crest (no overshoot); continuous ejecta to 2.15 Ra thinning as
// (Rc / R)^3.86 (their eq. 6.75.1). Lip and ejecta hold about 1.1 times the bowl's volume (broken soil bulks).
static constexpr real_t EDIT_CLEAR_DEPTH = 0.05; // moved ground (m) that clears plants, edit_heights' default
void Landscape3D::add_crater(const Vector3 &p_position, real_t p_radius, real_t p_depth, uint32_t p_clear) {
	ERR_FAIL_COND_MSG(p_radius <= 0.0, "Landscape3D.add_crater: the radius must be over 0.");
	const real_t ra = p_radius;
	const real_t da = p_depth < 0.0 ? real_t(0.5) * ra : p_depth;
	const real_t rc = 1.25 * ra, re = 2.15 * ra;
	const real_t lip = 0.25 * da;
	// Half the grid's spacing a pixel, so the grid's points read the profile, not a blur of it.
	const real_t cell = MAX(spacing * 0.5, real_t(0.05));
	const int n = MIN(int(Math::ceil(2.0 * re / cell)) + 1, 4096);
	const real_t size = n * cell;
	// Pixel centres on the grid's lattice (every other one a grid point), so the sampler reads them exactly.
	const Vector2 lattice = origin + (is_inside_tree() ? Vector2(get_global_transform().origin.x, get_global_transform().origin.z) : Vector2());
	const Vector2 corner = lattice + (((Vector2(p_position.x, p_position.z) - Vector2(size, size) * 0.5) - lattice) / cell).floor() * cell - Vector2(cell, cell) * 0.5;
	const Rect2 rect(corner, Vector2(size, size));
	Ref<Image> heights = Image::create_empty(n, n, false, Image::FORMAT_RF);
	Ref<Image> marks = Image::create_empty(n, n, false, Image::FORMAT_RGF);
	float *hw = reinterpret_cast<float *>(heights->ptrw());
	float *mw = reinterpret_cast<float *>(marks->ptrw());
	for (int j = 0; j < n; j++) {
		for (int i = 0; i < n; i++) {
			const real_t dx = rect.position.x + (i + 0.5) * cell - p_position.x;
			const real_t dz = rect.position.y + (j + 0.5) * cell - p_position.z;
			const real_t r = Math::sqrt(dx * dx + dz * dz);
			real_t h = 0.0;
			float disturbed = 0.0f, scorch = 0.0f;
			if (r < ra) {
				const real_t t = r / ra;
				h = -da * (1.0 - t * t);
				disturbed = 1.0f;
				scorch = float(1.0 - Math::smoothstep(real_t(0.6), real_t(1.0), t) * 0.6);
			} else if (r < rc) {
				const real_t t = (r - ra) / (rc - ra);
				h = da * (0.5 * t - 0.25 * t * t); // h(0) = 0, h'(0) the wall's 2 Da / Ra, h(1) = 0.25 Da, h'(1) = 0
				disturbed = 1.0f;
				scorch = float(0.4 * (1.0 - t));
			} else if (r < re) {
				h = lip * Math::pow(rc / r, real_t(3.86)) * (1.0 - Math::smoothstep(real_t(0.85) * re, re, r));
				// Thrown soil covers the ground where it lies thick enough to bury the sward: half its mark at the depth
				// that clears plants (below), so the soil drawn and the blades taken away end together.
				disturbed = float(Math::smoothstep(real_t(0.0), real_t(2.0) * EDIT_CLEAR_DEPTH, h));
			}
			hw[j * n + i] = float(h);
			mw[(j * n + i) * 2] = disturbed;
			mw[(j * n + i) * 2 + 1] = scorch;
		}
	}
	edit_heights(rect, heights, EDIT_ADD, 1.0, marks, p_clear, EDIT_CLEAR_DEPTH);
}

// Between worker batches: none of the jobs that read the grid (meshes, pages, blocks, tile gaps, the 4 m grid's
// misses) is running.
bool Landscape3D::_edits_safe() const {
	return !chunks.is_empty() && mesh_group < 0 && height_group < 0 && block_group < 0 && tile_group < 0 && miss_group < 0;
}

void Landscape3D::_apply_edits() {
	if (edit_queue.is_empty() || chunks.is_empty()) {
		return;
	}
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	// Stops what reads the grid: the mesh batch is made again, the reads finish first (as a touch-up does).
	_cancel_meshes();
	_finish_heights(true);
	_finish_blocks(true);
	_cancel_tiles();
	_cancel_miss();
	edit_wait_frames = 0;
	const Transform3D xf = is_inside_tree() ? get_global_transform() : Transform3D();
	const uint64_t relief_before = _relief_gens();
	Rect2i points;
	float change = 0.0f;
	{
		RWLockWrite hl(heights_lock);
		for (const EditRequest &req : edit_queue) {
			_apply_edit_request(req, xf, points, change);
		}
		// The covered points and the flag readers check first.
		_edit_bounds();
		if (edit_spacing <= 0.0) {
			edit_origin = origin;
			edit_spacing = spacing;
		}
		_bump_height_gen();
	}
	edit_queue.clear();
	if (points.has_area()) {
		edit_gen++;
		edit_state_hash = 0;
		edits_applied++;
		_edits_changed(points, change);
		// The relief maps redraw only this area, unless something else changed the ground since they were drawn.
		const Rect2 local(origin + Vector2(points.position) * spacing - Vector2(spacing, spacing), Vector2(points.size) * spacing + Vector2(2.0 * spacing, 2.0 * spacing));
		if (relief_before == (relief_dirty.has_area() ? relief_dirty_gens : relief_gens)) {
			relief_dirty = relief_dirty.has_area() ? relief_dirty.merge(local) : local;
			relief_dirty_gens = _relief_gens();
		} else {
			relief_dirty = Rect2();
		}
	}
	last_edit_msec = double(OS::get_singleton()->get_ticks_usec() - t0) / 1000.0;
}

void Landscape3D::_apply_edit_request(const EditRequest &p_req, const Transform3D &p_xf, Rect2i &r_points, float &r_change) {
	if (vw < 1 || vh < 1) {
		return;
	}
	// The rect's points on the grid (landscape space).
	const Transform3D inv = p_xf.affine_inverse();
	Vector2 lo(1e30f, 1e30f), hi(-1e30f, -1e30f);
	for (int k = 0; k < 4; k++) {
		const Vector3 c = inv.xform(Vector3((k & 1) ? p_req.rect.get_end().x : p_req.rect.position.x, 0, (k & 2) ? p_req.rect.get_end().y : p_req.rect.position.y));
		lo = lo.min(Vector2(c.x, c.z));
		hi = hi.max(Vector2(c.x, c.z));
	}
	const int px0 = CLAMP(int(Math::ceil((lo.x - origin.x) / spacing - 1e-4)), 0, vw - 1), px1 = CLAMP(int(Math::floor((hi.x - origin.x) / spacing + 1e-4)), 0, vw - 1);
	const int pz0 = CLAMP(int(Math::ceil((lo.y - origin.y) / spacing - 1e-4)), 0, vh - 1), pz1 = CLAMP(int(Math::floor((hi.y - origin.y) / spacing + 1e-4)), 0, vh - 1);
	if (px1 < px0 || pz1 < pz0 || lo.x > origin.x + (vw - 1) * spacing || lo.y > origin.y + (vh - 1) * spacing || hi.x < origin.x || hi.y < origin.y) {
		return;
	}
	EditSampler hs, ms;
	const bool has_h = hs.open(p_req.heights, p_req.rect);
	const bool has_m = ms.open(p_req.marks, p_req.rect);
	Rect2i touched;
	for (int z = pz0; z <= pz1; z++) {
		for (int x = px0; x <= px1; x++) {
			const Vector3 wp = p_xf.xform(Vector3(origin.x + x * spacing, 0.0, origin.y + z * spacing));
			float t = 0.0f, wgt = float(p_req.weight);
			bool moves = false;
			if (has_h && hs.sample(wp.x, wp.z, 0, t)) {
				if (p_req.weighted) {
					float g = 1.0f;
					if (hs.sample(wp.x, wp.z, 1, g)) {
						wgt *= CLAMP(g, 0.0f, 1.0f);
					}
				}
				moves = wgt > 0.0f;
			}
			float md = 0.0f, msc = 0.0f;
			const bool marked = has_m && ms.sample(wp.x, wp.z, 0, md) && ms.sample(wp.x, wp.z, 1, msc) && (md > 0.004f || msc > 0.004f);
			if (!moves && !marked) {
				continue;
			}
			const Vector2i key(x / EDIT_TILE, z / EDIT_TILE);
			EditTile *tile = edit_tiles.getptr(key);
			if (!tile) {
				tile = &edit_tiles.insert(key, EditTile())->value;
			}
			const int i = (z % EDIT_TILE) * EDIT_TILE + x % EDIT_TILE;
			const float old = tile->offset[i];
			float now = old;
			if (moves) {
				switch (p_req.mode) {
					case EDIT_ADD: {
						now = old + t * wgt;
					} break;
					case EDIT_SET:
					case EDIT_LOWER:
					case EDIT_RAISE: {
						const float base = _source_point(x, z, old);
						float target = t;
						if (p_req.mode == EDIT_LOWER) {
							target = MIN(base + old, t);
						} else if (p_req.mode == EDIT_RAISE) {
							target = MAX(base + old, t);
						}
						now = Math::lerp(old, target - base, wgt);
					} break;
				}
			}
			if (marked) {
				tile->disturbed[i] = MAX(tile->disturbed[i], uint8_t(CLAMP(md * 255.0f + 0.5f, 0.0f, 255.0f)));
				tile->scorch[i] = MAX(tile->scorch[i], uint8_t(CLAMP(msc * 255.0f + 0.5f, 0.0f, 255.0f)));
			}
			// A mark clears from a half on, where the material draws more turned soil than grass.
			if (p_req.clear && (MAX(md, msc) >= 0.5f || Math::abs(now - old) > float(p_req.clear_above))) {
				if (tile->cleared.is_empty()) {
					tile->cleared.resize_initialized(EDIT_TILE * EDIT_TILE);
				}
				tile->cleared.write[i] |= uint8_t(p_req.clear);
			}
			const Rect2i pr(x, z, 1, 1);
			touched = touched.has_area() ? touched.merge(pr) : pr;
			if (now != old) {
				tile->offset[i] = now;
				_patch_point(x, z, now - old);
				r_change = MAX(r_change, Math::abs(now - old));
			}
		}
	}
	if (touched.has_area()) {
		r_points = r_points.has_area() ? r_points.merge(touched) : touched;
	}
}

// After the layer changed over p_points (valid points): the chunks over them and their neighbours' normals measured
// again, new meshes (and BLASes under path tracing), collision, occluder, tiles, the virtual texture's pages there,
// and every reader of the ground told.
void Landscape3D::_edits_changed(const Rect2i &p_points, float p_change) {
	const int q = chunk_quads;
	const int px1 = p_points.get_end().x - 1 == vw - 1 ? gw - 1 : p_points.get_end().x - 1;
	const int pz1 = p_points.get_end().y - 1 == vh - 1 ? gh - 1 : p_points.get_end().y - 1;
	const int x0 = CLAMP((p_points.position.x - 2) / q, 0, cw - 1), x1 = CLAMP((px1 + 1) / q, 0, cw - 1);
	const int z0 = CLAMP((p_points.position.y - 2) / q, 0, ch - 1), z1 = CLAMP((pz1 + 1) / q, 0, ch - 1);
	LocalVector<int> list;
	for (int cz = z0; cz <= z1; cz++) {
		for (int cx = x0; cx <= x1; cx++) {
			list.push_back(cz * cw + cx);
		}
	}
	TerrainClimate::parallel_for(int(list.size()), [&](int k) {
		_remeasure_edited(list[k]);
	});
	for (const int ci : list) {
		_occ_mark(ci);
		_refresh_tile_stats(ci);
		_bump_chunk_gen(ci, MAX(p_change, float(spacing * 0.25)));
		if (chunks[ci].body.is_valid()) {
			_free_collision(ci); // built again on the new ground by _update_collision
		}
	}
	_edit_tile_geo(Rect2i(p_points.position, Vector2i(px1 + 1, pz1 + 1) - p_points.position), p_change);
	last_edit_chunks = int(list.size());
	// The rect in world space (landscape space plus the node's offset, as the other maps take it).
	const Vector3 o = is_inside_tree() ? get_global_transform().origin : Vector3();
	const Rect2 local(origin + Vector2(p_points.position) * spacing, Vector2(p_points.size - Vector2i(1, 1)) * spacing);
	const Rect2 world = Rect2(local.position + Vector2(o.x, o.z), local.size).grow(spacing);
	last_edit_rect = world;
	if (virtual_texture.is_valid()) {
		virtual_texture->invalidate(world.grow(8.0 + MAX(cliff_relief, bank_relief)));
	}
	lods_dirty = true;
	_update_collision();
	if (is_inside_tree()) {
		_relief_changed(local.grow(spacing));
		WorldContracts::ground()->notify_ground_edited(world);
		if (WorldContracts::get_singleton()) {
			WorldContracts::get_singleton()->emit_signal(SNAME("exclusions_changed"), world);
		}
		emit_signal(SNAME("heights_edited"), world);
	}
}

// A chunk's errors, range and steep cells after its heights changed in place: from its own heights where it holds
// them, and (streamed) the 4 m grid's for when it draws from that (a dropped page goes back to them).
void Landscape3D::_remeasure_edited(int p_chunk) {
	Chunk &c = chunks[p_chunk];
	const int cx = p_chunk % cw, cz = p_chunk / cw;
	const int row = chunk_quads + 1;
	if (paged) {
		LocalVector<float> b;
		b.resize(row * row);
		for (int j = 0; j <= chunk_quads; j += 4) {
			for (int i = 0; i <= chunk_quads; i += 4) {
				b[j * row + i] = _coarse_h(cx * chunk_quads + i, cz * chunk_quads + j);
			}
		}
		Chunk coarse_c;
		SteepCells steep;
		_measure(b.ptr(), row, coarse_c.error, coarse_c.min_h, coarse_c.max_h, 4, &steep);
		_coarse_errors(coarse_c);
		memcpy(c.coarse_error, coarse_c.error, sizeof(c.coarse_error));
		c.coarse_min = coarse_c.min_h;
		c.coarse_max = coarse_c.max_h;
		if (!c.page.is_empty()) {
			_measure(c.page.ptr(), row, c.error, c.min_h, c.max_h, 1, &c.steep);
		} else {
			memcpy(c.error, c.coarse_error, sizeof(c.error));
			c.min_h = c.coarse_min;
			c.max_h = c.coarse_max;
			c.steep = steep;
		}
		return;
	}
	_measure_chunk(cx, cz);
	if (_stream_generator() && !c.fine) {
		// Interpolated between the 4 m points: the finer levels wait for the read, as rebuild() leaves them.
		for (int l = 0; l < COARSE; l++) {
			c.error[l] = UNREAD_ERROR;
		}
		for (int l = COARSE; l < levels; l++) {
			c.error[l] += coarse_miss[l];
		}
		for (int l = COARSE + 1; l < levels; l++) {
			c.error[l] = MAX(c.error[l], c.error[l - 1]);
		}
	}
	memcpy(c.coarse_error, c.error, sizeof(c.error));
	c.coarse_min = c.min_h;
	c.coarse_max = c.max_h;
}

// The quadtree tiles' own gaps over the edit: the gap at the points the edit moved measured again on the new ground,
// and, where one of a tile's own vertices moved, its gap elsewhere grown by the most a vertex moved (the tile's
// surface moves no more than its vertices). A tile's gap never shrinks here (the rest of it is not measured again).
void Landscape3D::_edit_tile_geo(const Rect2i &p_points, float p_change) {
	if (tree_depth <= 0 || levels < 2) {
		return;
	}
	const int tl = levels - 1;
	const int r = 1 << ref_level;
	const int row = (chunk_quads >> tl) + 1;
	const LocalVector<int> &idx = indices[tl][0];
	const Vector2i e0 = p_points.position, e1 = p_points.get_end(); // e1 exclusive
	for (int d = 1; d <= tree_depth; d++) {
		const int span = chunk_quads << d;
		const int s = 1 << (tl + d);
		const int tx0 = MAX(0, (e0.x - 1) / span), tx1 = MIN(tile_w[d] - 1, (e1.x) / span);
		const int tz0 = MAX(0, (e0.y - 1) / span), tz1 = MIN(tile_h[d] - 1, (e1.y) / span);
		for (int tz = tz0; tz <= tz1; tz++) {
			for (int tx = tx0; tx <= tx1; tx++) {
				Tile &t = tiles[d][tz * tile_w[d] + tx];
				if (!t.inside) {
					continue;
				}
				const int gx = tx * span, gz = tz * span;
				// A tile vertex inside the edit?
				bool vertex = false;
				for (int vz = ((MAX(e0.y, gz) - gz + s - 1) / s) * s; vz <= span && gz + vz < e1.y && !vertex; vz += s) {
					vertex = ((MAX(e0.x, gx) - gx + s - 1) / s) * s <= span && gx + ((MAX(e0.x, gx) - gx + s - 1) / s) * s < e1.x;
				}
				float err = t.geo + (vertex ? p_change : 0.0f);
				for (uint32_t k = 0; k + 2 < idx.size(); k += 3) {
					int px[3], pz[3];
					float ph[3];
					for (int v = 0; v < 3; v++) {
						px[v] = (idx[k + v] % row) * s;
						pz[v] = (idx[k + v] / row) * s;
						ph[v] = _h(gx + px[v], gz + pz[v]);
					}
					const float den = float(int64_t(pz[1] - pz[2]) * (px[0] - px[2]) + int64_t(px[2] - px[1]) * (pz[0] - pz[2]));
					if (den == 0.0f) {
						continue;
					}
					// The triangle's box against the edit, on the reference lattice.
					const int bx0 = MAX(MIN(px[0], MIN(px[1], px[2])), ((e0.x - 1 - gx + r - 1) / r) * r);
					const int bx1 = MIN(MAX(px[0], MAX(px[1], px[2])), e1.x - gx);
					const int bz0 = MAX(MIN(pz[0], MIN(pz[1], pz[2])), ((e0.y - 1 - gz + r - 1) / r) * r);
					const int bz1 = MIN(MAX(pz[0], MAX(pz[1], pz[2])), e1.y - gz);
					for (int z = MAX(bz0, 0); z <= bz1; z += r) {
						for (int x = MAX(bx0, 0); x <= bx1; x += r) {
							const float wa = float(int64_t(pz[1] - pz[2]) * (x - px[2]) + int64_t(px[2] - px[1]) * (z - pz[2])) / den;
							const float wb = float(int64_t(pz[2] - pz[0]) * (x - px[2]) + int64_t(px[0] - px[2]) * (z - pz[2])) / den;
							const float wc = 1.0f - wa - wb;
							if (wa < -1e-5f || wb < -1e-5f || wc < -1e-5f) {
								continue;
							}
							err = MAX(err, Math::abs(wa * ph[0] + wb * ph[1] + wc * ph[2] - _h(gx + x, gz + z)));
						}
					}
				}
				t.geo = err;
			}
		}
	}
	_aggregate_tiles();
}

/* Readers */

real_t Landscape3D::get_edit_offset(const Vector3 &p_position) const {
	if (!has_edits.load()) {
		return 0.0;
	}
	RWLockRead hl(heights_lock);
	const Vector3 p = (is_inside_tree() ? get_global_transform().affine_inverse() : Transform3D()).xform(p_position);
	return _edit_at_local((p.x - origin.x) / spacing, (p.z - origin.y) / spacing);
}

Vector2 Landscape3D::get_edit_marks(const Vector3 &p_position) const {
	if (!has_edits.load()) {
		return Vector2();
	}
	RWLockRead hl(heights_lock);
	const Vector3 p = (is_inside_tree() ? get_global_transform().affine_inverse() : Transform3D()).xform(p_position);
	return _marks_at_local((p.x - origin.x) / spacing, (p.z - origin.y) / spacing);
}

real_t Landscape3D::get_source_height(const Vector3 &p_position) const {
	return get_height(p_position) - get_edit_offset(p_position);
}

float Landscape3D::contract_relief_edit_at(const Vector3 &p_position) const {
	return float(get_edit_offset(p_position));
}

Vector3 Landscape3D::edits_for_source_at(const Object *p_source, const Vector3 &p_position) {
	MutexLock rl(edit_registry_mutex);
	for (const Landscape3D *l : edit_registry) {
		if (!l->has_edits.load()) {
			continue;
		}
		// By the id the main thread stored at rebuild: no scene tree walk off the main thread.
		if (p_source && l->edit_source.load() != uint64_t(p_source->get_instance_id())) {
			continue;
		}
		// The first landscape whose edits reach the point (two over one source may edit apart).
		const Vector2 m = l->get_edit_marks(p_position);
		const Vector3 r(l->get_edit_offset(p_position), m.x, m.y);
		if (r != Vector3()) {
			return r;
		}
	}
	return Vector3();
}

// One grid shape per layer tile holding cleared points: placers keep the kinds there off.
void Landscape3D::exclusion_shapes(uint32_t p_kind, LocalVector<WorldExclusionShape> &r_shapes) const {
	if (!has_edits.load() || !is_inside_tree()) {
		return;
	}
	const Vector3 o = get_global_transform().origin;
	RWLockRead hl(heights_lock);
	for (const KeyValue<Vector2i, EditTile> &kv : edit_tiles) {
		const EditTile &t = kv.value;
		if (t.cleared.is_empty()) {
			continue;
		}
		uint8_t any = 0;
		for (const uint8_t b : t.cleared) {
			any |= b;
		}
		if (!(any & p_kind)) {
			continue;
		}
		WorldExclusionShape s;
		s.type = WorldExclusionShape::TYPE_GRID;
		s.kinds = any;
		// The tile's points and one more all round, so the edge reads across tiles without a seam.
		const int gs = EDIT_TILE + 2;
		s.grid_size = Vector2i(gs, gs);
		s.grid.resize_initialized(gs * gs);
		s.grid_cover.resize_initialized(gs * gs);
		uint8_t *gw = s.grid.ptrw();
		uint8_t *gc = s.grid_cover.ptrw();
		const EditTile *near[3][3];
		for (int j = 0; j < 3; j++) {
			for (int i = 0; i < 3; i++) {
				near[j][i] = edit_tiles.getptr(kv.key + Vector2i(i - 1, j - 1));
			}
		}
		for (int j = 0; j < gs; j++) {
			for (int i = 0; i < gs; i++) {
				const int x = i - 1 + EDIT_TILE, z = j - 1 + EDIT_TILE;
				const EditTile *e = near[z / EDIT_TILE][x / EDIT_TILE];
				if (!e) {
					continue;
				}
				const int k = (z % EDIT_TILE) * EDIT_TILE + x % EDIT_TILE;
				gw[j * gs + i] = e->cleared.is_empty() ? uint8_t(0) : e->cleared[k];
				// Cleared by its movement alone: all of it. Else as far as its soil is turned.
				gc[j * gs + i] = gw[j * gs + i] && !e->disturbed[k] ? uint8_t(255) : e->disturbed[k];
			}
		}
		const Vector2 corner = origin + Vector2(kv.key * EDIT_TILE - Vector2i(1, 1)) * spacing + Vector2(o.x, o.z);
		s.to_local = Transform2D(0.0, Vector2(1.0 / spacing, 1.0 / spacing), 0.0, -corner / spacing);
		s.bounds = Rect2(corner, Vector2(gs - 1, gs - 1) * spacing);
		r_shapes.push_back(s);
	}
}

/* Saving and loading */

uint64_t Landscape3D::_edit_hash() {
	if (edit_state_hash != 0 || edit_tiles.is_empty()) {
		return edit_state_hash;
	}
	LocalVector<Vector2i> keys;
	for (const KeyValue<Vector2i, EditTile> &kv : edit_tiles) {
		keys.push_back(kv.key);
	}
	struct KeyLess {
		bool operator()(const Vector2i &a, const Vector2i &b) const { return a.y != b.y ? a.y < b.y : a.x < b.x; }
	};
	keys.sort_custom<KeyLess>();
	uint64_t h = 0x9e3779b97f4a7c15ull;
	for (const Vector2i &k : keys) {
		const EditTile &t = edit_tiles[k];
		h = hash_murmur3_one_64(uint64_t(uint32_t(k.x)) << 32 | uint32_t(k.y), h);
		h = hash_murmur3_buffer(t.offset, sizeof(t.offset), uint32_t(h)) ^ (h << 1);
	}
	edit_state_hash = h ? h : 1;
	return edit_state_hash;
}

// The layer as bytes: a header (magic, version, the grid it was made on, the tile count) and each tile's key, offsets
// (float), disturbed, scorch and cleared bytes, compressed with zstd. Read back, the same floats at every point.
PackedByteArray Landscape3D::get_height_edits() const {
	if (edit_tiles.is_empty()) {
		return edit_data_pending;
	}
	const int n = EDIT_TILE * EDIT_TILE;
	const size_t tile_bytes = sizeof(int32_t) * 2 + sizeof(float) * n + 3 * n;
	PackedByteArray raw;
	raw.resize(int64_t(sizeof(int32_t) * 4 + sizeof(double) * 3 + tile_bytes * edit_tiles.size()));
	uint8_t *w = raw.ptrw();
	auto put = [&](const void *p_data, size_t p_size) {
		memcpy(w, p_data, p_size);
		w += p_size;
	};
	const int32_t head[4] = { int32_t(EDIT_MAGIC), EDIT_VERSION, int32_t(edit_tiles.size()), EDIT_TILE };
	put(head, sizeof(head));
	const double grid[3] = { double(edit_spacing > 0.0 ? edit_origin.x : origin.x), double(edit_spacing > 0.0 ? edit_origin.y : origin.y), double(edit_spacing > 0.0 ? edit_spacing : spacing) };
	put(grid, sizeof(grid));
	for (const KeyValue<Vector2i, EditTile> &kv : edit_tiles) {
		const int32_t key[2] = { kv.key.x, kv.key.y };
		put(key, sizeof(key));
		put(kv.value.offset, sizeof(float) * n);
		put(kv.value.disturbed, n);
		put(kv.value.scorch, n);
		if (kv.value.cleared.is_empty()) {
			memset(w, 0, n);
			w += n;
		} else {
			put(kv.value.cleared.ptr(), n);
		}
	}
	PackedByteArray out;
	out.resize(int64_t(sizeof(int64_t)) + Compression::get_max_compressed_buffer_size(raw.size(), Compression::MODE_ZSTD));
	const int64_t raw_size = raw.size();
	memcpy(out.ptrw(), &raw_size, sizeof(raw_size));
	const int64_t packed = Compression::compress(out.ptrw() + sizeof(int64_t), raw.ptr(), raw.size(), Compression::MODE_ZSTD);
	ERR_FAIL_COND_V(packed < 0, PackedByteArray());
	out.resize(int64_t(sizeof(int64_t)) + packed);
	return out;
}

void Landscape3D::set_height_edits(const PackedByteArray &p_data) {
	if (chunks.is_empty()) {
		// Before the grid exists (a scene loading): the layer is read once rebuild() has placed the grid.
		edit_data_pending = p_data;
		return;
	}
	_load_edit_data(p_data);
}

// Reads a saved layer (get_height_edits' bytes) into r_tiles, with the grid it was made on. False when it is not one.
bool Landscape3D::_parse_edit_data(const PackedByteArray &p_data, HashMap<Vector2i, EditTile> &r_tiles, Vector2 &r_origin, real_t &r_spacing) {
	r_tiles.clear();
	if (p_data.size() <= int64_t(sizeof(int64_t))) {
		return true; // no edits
	}
	int64_t raw_size = 0;
	memcpy(&raw_size, p_data.ptr(), sizeof(raw_size));
	ERR_FAIL_COND_V_MSG(raw_size <= 0 || raw_size > (int64_t(1) << 34), false, "Landscape3D: height_edits is not a saved edit layer.");
	PackedByteArray raw;
	raw.resize(raw_size);
	const int64_t got = Compression::decompress(raw.ptrw(), raw_size, p_data.ptr() + sizeof(int64_t), p_data.size() - sizeof(int64_t), Compression::MODE_ZSTD);
	ERR_FAIL_COND_V_MSG(got != raw_size, false, "Landscape3D: height_edits could not be read.");
	const uint8_t *r = raw.ptr();
	const uint8_t *end = r + raw.size();
	auto get = [&](void *p_out, size_t p_size) {
		if (r + p_size > end) {
			return false;
		}
		memcpy(p_out, r, p_size);
		r += p_size;
		return true;
	};
	int32_t head[4] = {};
	double grid[3] = {};
	ERR_FAIL_COND_V_MSG(!get(head, sizeof(head)) || head[0] != int32_t(EDIT_MAGIC) || head[1] != EDIT_VERSION || head[3] != EDIT_TILE, false, "Landscape3D: height_edits has an unknown layout.");
	ERR_FAIL_COND_V(!get(grid, sizeof(grid)), false);
	r_origin = Vector2(grid[0], grid[1]);
	r_spacing = real_t(grid[2]);
	const int n = EDIT_TILE * EDIT_TILE;
	LocalVector<uint8_t> cleared;
	cleared.resize(n);
	for (int k = 0; k < head[2]; k++) {
		int32_t key[2];
		EditTile t;
		ERR_FAIL_COND_V_MSG(!get(key, sizeof(key)) || !get(t.offset, sizeof(float) * n) || !get(t.disturbed, n) || !get(t.scorch, n) || !get(cleared.ptr(), n), false, "Landscape3D: height_edits is cut short.");
		bool any = false;
		for (int i = 0; i < n && !any; i++) {
			any = cleared[i] != 0;
		}
		if (any) {
			t.cleared.resize(n);
			memcpy(t.cleared.ptrw(), cleared.ptr(), n);
		}
		r_tiles.insert(Vector2i(key[0], key[1]), t);
	}
	return true;
}

void Landscape3D::_edit_bounds() {
	edit_points = Rect2i();
	for (const KeyValue<Vector2i, EditTile> &kv : edit_tiles) {
		const Rect2i rr(kv.key * EDIT_TILE, Vector2i(EDIT_TILE, EDIT_TILE));
		edit_points = edit_points.has_area() ? edit_points.merge(rr) : rr;
	}
	has_edits.store(!edit_tiles.is_empty());
}

// The saved layer replaces the current one; the grid is patched by the difference at every point either covers.
void Landscape3D::_load_edit_data(const PackedByteArray &p_data) {
	HashMap<Vector2i, EditTile> loaded;
	Vector2 l_origin = origin;
	real_t l_spacing = spacing;
	if (!_parse_edit_data(p_data, loaded, l_origin, l_spacing)) {
		return;
	}
	// Into the grid as one replacement: a request per point would read the source; the difference is exact.
	_cancel_meshes();
	_finish_heights(true);
	_finish_blocks(true);
	_cancel_tiles();
	_cancel_miss();
	const uint64_t relief_before = _relief_gens();
	Rect2i points;
	float change = 0.0f;
	{
		RWLockWrite hl(heights_lock);
		HashMap<Vector2i, EditTile> old(edit_tiles);
		edit_tiles = loaded;
		edit_origin = l_origin;
		edit_spacing = l_spacing;
		// A layer made on another grid moves onto this one (bilinear between its points).
		if (!origin.is_equal_approx(l_origin) || !Math::is_equal_approx(spacing, l_spacing)) {
			_move_edits_to_grid();
		}
		HashSet<Vector2i> keys;
		for (const KeyValue<Vector2i, EditTile> &kv : old) {
			keys.insert(kv.key);
		}
		for (const KeyValue<Vector2i, EditTile> &kv : edit_tiles) {
			keys.insert(kv.key);
		}
		for (const Vector2i &k : keys) {
			const EditTile *a = old.getptr(k);
			const EditTile *b = edit_tiles.getptr(k);
			for (int j = 0; j < EDIT_TILE; j++) {
				const int z = k.y * EDIT_TILE + j;
				if (z >= vh) {
					break;
				}
				for (int i = 0; i < EDIT_TILE; i++) {
					const int x = k.x * EDIT_TILE + i;
					if (x >= vw) {
						break;
					}
					const int idx = j * EDIT_TILE + i;
					const float d = (b ? b->offset[idx] : 0.0f) - (a ? a->offset[idx] : 0.0f);
					const bool marks = (a && (a->disturbed[idx] || a->scorch[idx])) || (b && (b->disturbed[idx] || b->scorch[idx]));
					if (d != 0.0f) {
						_patch_point(x, z, d);
						change = MAX(change, Math::abs(d));
					}
					if (d != 0.0f || marks) {
						const Rect2i pr(x, z, 1, 1);
						points = points.has_area() ? points.merge(pr) : pr;
					}
				}
			}
		}
		_edit_bounds();
		_bump_height_gen();
	}
	if (points.has_area()) {
		edit_gen++;
		edit_state_hash = 0;
		_edits_changed(points, change);
		const Rect2 local(origin + Vector2(points.position) * spacing - Vector2(spacing, spacing), Vector2(points.size) * spacing + Vector2(2.0 * spacing, 2.0 * spacing));
		if (relief_before == (relief_dirty.has_area() ? relief_dirty_gens : relief_gens)) {
			relief_dirty = relief_dirty.has_area() ? relief_dirty.merge(local) : local;
			relief_dirty_gens = _relief_gens();
		} else {
			relief_dirty = Rect2();
		}
	}
}

// The layer's points were made on another grid (edit_origin, edit_spacing): each new grid point takes the old layer's
// bilinear value at its place (the marks and clearings the nearest old point's). Under heights_lock (write). The
// grid itself is not patched: rebuild() calls this before it reads the heights.
void Landscape3D::_move_edits_to_grid() {
	if (edit_tiles.is_empty() || edit_spacing <= 0.0 || (origin.is_equal_approx(edit_origin) && Math::is_equal_approx(spacing, edit_spacing))) {
		edit_origin = origin;
		edit_spacing = spacing;
		return;
	}
	HashMap<Vector2i, EditTile> from(edit_tiles);
	edit_tiles.clear();
	auto old_tile = [&](int p_x, int p_z) -> const EditTile * {
		if (p_x < 0 || p_z < 0) {
			return nullptr;
		}
		return from.getptr(Vector2i(p_x / EDIT_TILE, p_z / EDIT_TILE));
	};
	auto old_off = [&](int p_x, int p_z) {
		const EditTile *t = old_tile(p_x, p_z);
		return t ? t->offset[(p_z % EDIT_TILE) * EDIT_TILE + p_x % EDIT_TILE] : 0.0f;
	};
	for (const KeyValue<Vector2i, EditTile> &kv : from) {
		// The old tile's extent on the new grid.
		const Vector2 a = edit_origin + Vector2(kv.key * EDIT_TILE) * edit_spacing;
		const Vector2 b = a + Vector2(EDIT_TILE, EDIT_TILE) * edit_spacing;
		const int nx0 = MAX(0, int(Math::floor((a.x - origin.x) / spacing)) - 1), nx1 = MIN(vw - 1, int(Math::ceil((b.x - origin.x) / spacing)) + 1);
		const int nz0 = MAX(0, int(Math::floor((a.y - origin.y) / spacing)) - 1), nz1 = MIN(vh - 1, int(Math::ceil((b.y - origin.y) / spacing)) + 1);
		for (int z = nz0; z <= nz1; z++) {
			for (int x = nx0; x <= nx1; x++) {
				const real_t fx = (origin.x + x * spacing - edit_origin.x) / edit_spacing, fz = (origin.y + z * spacing - edit_origin.y) / edit_spacing;
				const int ix = int(Math::floor(fx)), iz = int(Math::floor(fz));
				const float u = float(fx - ix), v = float(fz - iz);
				const float off = Math::lerp(Math::lerp(old_off(ix, iz), old_off(ix + 1, iz), u), Math::lerp(old_off(ix, iz + 1), old_off(ix + 1, iz + 1), u), v);
				const int nx = int(Math::round(fx)), nz = int(Math::round(fz));
				const EditTile *nt = old_tile(nx, nz);
				const int ni = (nz % EDIT_TILE) * EDIT_TILE + nx % EDIT_TILE;
				const bool marks = nt && (nt->disturbed[ni] || nt->scorch[ni] || (!nt->cleared.is_empty() && nt->cleared[ni]));
				if (off == 0.0f && !marks) {
					continue;
				}
				const Vector2i key(x / EDIT_TILE, z / EDIT_TILE);
				EditTile *t = edit_tiles.getptr(key);
				if (!t) {
					t = &edit_tiles.insert(key, EditTile())->value;
				}
				const int i = (z % EDIT_TILE) * EDIT_TILE + x % EDIT_TILE;
				t->offset[i] = off;
				if (nt) {
					t->disturbed[i] = nt->disturbed[ni];
					t->scorch[i] = nt->scorch[ni];
					if (!nt->cleared.is_empty() && nt->cleared[ni]) {
						if (t->cleared.is_empty()) {
							t->cleared.resize_initialized(EDIT_TILE * EDIT_TILE);
						}
						t->cleared.write[i] = nt->cleared[ni];
					}
				}
			}
		}
	}
	edit_origin = origin;
	edit_spacing = spacing;
	_edit_bounds();
	edit_state_hash = 0;
}

void Landscape3D::clear_edits() {
	edit_queue.clear();
	edit_data_pending.clear();
	if (edit_tiles.is_empty()) {
		return;
	}
	if (chunks.is_empty()) {
		edit_tiles.clear();
		edit_points = Rect2i();
		has_edits.store(false);
		edit_gen++;
		edit_state_hash = 0;
		return;
	}
	_load_edit_data(PackedByteArray());
}
