/**************************************************************************/
/*  landscape_3d.cpp                                                      */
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

#include "landscape_3d.h"

#include "terrain_climate.h"
#include "terrain_generator_3d.h"
#include "world_cache.h"
#include "world_progress.h"

#include "core/config/project_settings.h"
#include "core/math/geometry_2d.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/script_instance.h"
#include "core/os/os.h"
#include "core/templates/hash_set.h"
#include "core/templates/sort_array.h"
#include "scene/3d/camera_3d.h"
#include "scene/main/viewport.h"
#include "scene/resources/3d/world_3d.h"
#include "scene/scene_string_names.h"
#include "servers/physics_3d/physics_server_3d.h"
#include "servers/rendering/rendering_device.h"
#include "servers/rendering/rendering_perf_features.h"
#include "servers/rendering/rendering_server.h"

#include "modules/world/streaming_source_3d.h"
#include "modules/world/world_contracts.h"

#ifdef TOOLS_ENABLED
#include "editor/editor_interface.h"
#endif

// Frames an unused mesh (and so its BLAS) stays, in case the camera comes back.
static const uint64_t MESH_TTL = 600;
// Error of the levels below COARSE in a chunk not read in full: never picked.
static const float UNREAD = Landscape3D::UNREAD_ERROR;
// rebuild() reads before the first frame the chunks whose 4 m grid would be off by more than this many times
// lod_error there; the rest the view needs come in over the next frames, nearest first.
static const real_t FIRST_VIEW_SLACK = 4.0;
// Metres per pixel past which the cliff and bank relief leaves the mesh: the material fades the beds and joints from
// its normals into its roughness between 0.3 and 0.6 (TerrainMaterial3D, cl_eta), so the mesh drops them at the end.
static const real_t RELIEF_FADE_M = 0.6;

float Landscape3D::_h(int p_x, int p_z) const {
	const int x = CLAMP(p_x, 0, gw - 1), z = CLAMP(p_z, 0, gh - 1);
	if (!paged) {
		return heights[size_t(z) * gw + x];
	}
	const int q = chunk_quads, row = q + 1;
	const int cx = MIN(x / q, cw - 1), cz = MIN(z / q, ch - 1);
	const int lx = x - cx * q, lz = z - cz * q;
	const Chunk &c = chunks[cz * cw + cx];
	if (!c.page.is_empty()) {
		return c.page[lz * row + lx];
	}
	// A point on a chunk's edge is in its neighbours' pages too.
	if (lx == 0 && cx > 0 && !chunks[cz * cw + cx - 1].page.is_empty()) {
		return chunks[cz * cw + cx - 1].page[lz * row + q];
	}
	if (lz == 0 && cz > 0 && !chunks[(cz - 1) * cw + cx].page.is_empty()) {
		return chunks[(cz - 1) * cw + cx].page[q * row + lx];
	}
	if (lx == 0 && lz == 0 && cx > 0 && cz > 0 && !chunks[(cz - 1) * cw + cx - 1].page.is_empty()) {
		return chunks[(cz - 1) * cw + cx - 1].page[q * row + q];
	}
	return _coarse_h(x, z);
}

// Between the 4 m points, bilinear from them (as the grid was filled before a chunk is read in full).
float Landscape3D::_coarse_h(int p_x, int p_z) const {
	const int x0 = p_x >> 2, z0 = p_z >> 2;
	const int x1 = MIN(x0 + 1, cgw - 1), z1 = MIN(z0 + 1, cgh - 1);
	const float fx = float(p_x & 3) * 0.25f, fz = float(p_z & 3) * 0.25f;
	const float a = Math::lerp(coarse[size_t(z0) * cgw + x0], coarse[size_t(z0) * cgw + x1], fx);
	const float b = Math::lerp(coarse[size_t(z1) * cgw + x0], coarse[size_t(z1) * cgw + x1], fx);
	return Math::lerp(a, b, fz);
}

// Central differences at 1 m. Where a chunk is not read yet its points between the 4 m grid are interpolated, and
// there this gives exactly the 4 m central difference at the 4 m points (the only ones its meshes use).
// At a crease (a dune's brink, a terrace edge, a cliff top: the slope changes by more than about 10 degrees between
// one side of the point and the other) the central difference averages the two faces, and the light rounds the
// edge over two metres. There each axis takes the one-sided difference from the smoother side instead (the
// essentially non-oscillatory choice, Harten et al. 1987: the stencil with the smaller second difference), so the
// faces next to an edge keep their own slope and the edge stays sharp in the shading as in the geometry.
static _FORCE_INLINE_ real_t _eno_slope(float a2, float a1, float c, float b1, float b2, real_t p_spacing, float p_loose) {
	const real_t back = c - a1, fwd = b1 - c;
	const real_t central = 0.5f * (back + fwd);
	const real_t kink = Math::abs(fwd - back) / p_spacing;
	if (kink < 0.18f) {
		return central;
	}
	const real_t eno = Math::abs(c - 2.0f * a1 + a2) <= Math::abs(b2 - 2.0f * b1 + c) ? back : fwd;
	const real_t t = CLAMP((kink - 0.18f) / (0.35f - 0.18f), real_t(0.0), real_t(1.0));
	// Loose soil (p_loose) holds no sharp edge: a crater's lip is a rounded crest narrower than a cell, not a crease.
	// The one-sided slope there gives the vertices the wall's own normal, so nothing says the surface curves and the
	// path tracer's shadow terminator lift (Hanika 2021) stays 0: whole triangles go black under a grazing sun. Bends
	// past 45 degrees of wall to level ground (a trench cut in firm soil) keep their edge.
	const real_t round = p_loose > 0.0f ? p_loose * (1.0f - CLAMP((kink - 1.0f) / 0.5f, real_t(0.0), real_t(1.0))) : real_t(0.0);
	return Math::lerp(central, eno, t * t * (3.0f - 2.0f * t) * (1.0f - round));
}

// The grid normals around the cliff chunk this thread is building (_build_cliff_surface): its relief reads the same
// grid normals tens of times over (each bilinear normal four, the weights' tent nine of those, the fold scale four),
// so each is worked out once per chunk. Filled as read; points outside fall through to _normal_eval.
struct LandscapeNormalCache {
	const Landscape3D *owner = nullptr;
	int x0 = 0, z0 = 0, w = 0, h = 0;
	LocalVector<Vector3> normals;
	LocalVector<uint8_t> has;
};
static thread_local LandscapeNormalCache *landscape_normal_cache = nullptr;

Vector3 Landscape3D::_normal(int p_x, int p_z) const {
	LandscapeNormalCache *nc = landscape_normal_cache;
	if (nc && nc->owner == this) {
		const int u = p_x - nc->x0, v = p_z - nc->z0;
		if (u >= 0 && v >= 0 && u < nc->w && v < nc->h) {
			const int i = v * nc->w + u;
			if (!nc->has[i]) {
				nc->normals[i] = _normal_eval(p_x, p_z);
				nc->has[i] = 1;
			}
			return nc->normals[i];
		}
	}
	// Outside a chunk build (relief_at for plants and stones: a plant's bank-edge search reads the relief at a few
	// hundred points 5 cm apart, each a tent of bilinear normals) the same grid normals come round again and again:
	// a small direct-mapped memo per thread, its entries valid only for the heights they were worked out from.
	struct Slot {
		uint64_t gen;
		int x, z;
		Vector3 n;
	};
	static constexpr int SLOTS = 4096;
	struct Memo {
		Slot *slots = nullptr;
		~Memo() {
			if (slots) {
				memdelete_arr(slots);
			}
		}
	};
	static thread_local Memo memo;
	if (unlikely(!memo.slots)) {
		memo.slots = memnew_arr(Slot, SLOTS);
		for (int i = 0; i < SLOTS; i++) {
			memo.slots[i].gen = 0;
		}
	}
	const uint64_t gen = height_gen.load(std::memory_order_acquire);
	Slot &s = memo.slots[(uint32_t(p_x) * 73856093u ^ uint32_t(p_z) * 19349663u) & (SLOTS - 1)];
	if (s.gen == gen && s.x == p_x && s.z == p_z) {
		return s.n;
	}
	const Vector3 n = _normal_eval(p_x, p_z);
	s.gen = gen;
	s.x = p_x;
	s.z = p_z;
	s.n = n;
	return n;
}

static std::atomic<uint64_t> landscape_height_gen_next{ 0 };

void Landscape3D::_bump_height_gen() {
	height_gen.store(landscape_height_gen_next.fetch_add(1) + 1, std::memory_order_release);
}

Vector3 Landscape3D::_normal_eval(int p_x, int p_z) const {
	const float c = _h(p_x, p_z);
	const float loose = _edit_loose(p_x, p_z);
	const real_t sx = _eno_slope(_h(p_x - 2, p_z), _h(p_x - 1, p_z), c, _h(p_x + 1, p_z), _h(p_x + 2, p_z), spacing, loose);
	const real_t sz = _eno_slope(_h(p_x, p_z - 2), _h(p_x, p_z - 1), c, _h(p_x, p_z + 1), _h(p_x, p_z + 2), spacing, loose);
	return Vector3(-sx, spacing, -sz).normalized();
}

// Indices of a chunk at p_level, in vertex rows of (n + 1), n = chunk_quads >> p_level. The grid is cut into 2 x 2
// cell blocks, each a fan of 8 triangles around its centre vertex; where p_mask flags a side whose neighbour is one
// level coarser (bit 0 -z, 1 +x, 2 +z, 3 -x), the blocks on that side skip its odd vertex and fan to the corners,
// which lie on the neighbour's coarser edge. Corner blocks with two flagged sides work the same way. All are made
// in rebuild(), so worker threads only read them.
const LocalVector<int> &Landscape3D::_indices(int p_level, int p_mask) {
	LocalVector<int> &r = indices[p_level][p_mask];
	if (!r.is_empty()) {
		return r;
	}
	const int n = chunk_quads >> p_level;
	const int row = n + 1;
	const int nb = n / 2;
	r.reserve(n * n * 6);
	for (int b = 0; b < nb; b++) {
		for (int a = 0; a < nb; a++) {
			const int x = 2 * a;
			const int z = 2 * b;
			const int c = (z + 1) * row + x + 1;
			int ring[8];
			int k = 0;
			ring[k++] = z * row + x;
			if (!(b == 0 && (p_mask & 1))) {
				ring[k++] = z * row + x + 1;
			}
			ring[k++] = z * row + x + 2;
			if (!(a == nb - 1 && (p_mask & 2))) {
				ring[k++] = (z + 1) * row + x + 2;
			}
			ring[k++] = (z + 2) * row + x + 2;
			if (!(b == nb - 1 && (p_mask & 4))) {
				ring[k++] = (z + 2) * row + x + 1;
			}
			ring[k++] = (z + 2) * row + x;
			if (!(a == 0 && (p_mask & 8))) {
				ring[k++] = (z + 1) * row + x;
			}
			for (int i = 0; i < k; i++) {
				r.push_back(ring[i]);
				r.push_back(ring[(i + 1) % k]);
				r.push_back(c);
			}
		}
	}
	return r;
}

// The drawn chunk's indices: _indices()' blocks, but where a block's sides all meet neighbours of its own level, its
// four quads are each cut along the diagonal whose ends differ least in height (the shorter diagonal in height,
// as a TIN follows breaklines; Garland and Heckbert 1995): a sharp crest or gully running across the grid followed
// the fan's fixed diagonals half the time and drew a sawtooth of 1 m teeth along every arete's skyline. Interior
// diagonals never cross a block's sides, so the edges shared with neighbours, and the cliff refinement's splits of
// them, are unchanged.
void Landscape3D::_crease_indices(int p_cx, int p_cz, int p_level, int p_mask, LocalVector<int> &r) const {
	_crease_indices_at(p_cx * chunk_quads, p_cz * chunk_quads, 1 << p_level, p_level, p_mask, r);
}

// The same over any square of the grid from (p_gx, p_gz), p_step points apart, with a level's chunk_quads >> p_level
// quads a side (a quadtree tile uses its coarsest chunk level's layout at its own step).
void Landscape3D::_crease_indices_at(int p_gx, int p_gz, int p_step, int p_level, int p_mask, LocalVector<int> &r) const {
	const int n = chunk_quads >> p_level;
	const int s = p_step;
	const int row = n + 1;
	const int nb = n / 2;
	const int gx = p_gx, gz = p_gz;
	r.clear();
	r.reserve(n * n * 6);
	auto hv = [&](int x, int z) { return _h(gx + x * s, gz + z * s); };
	for (int b = 0; b < nb; b++) {
		for (int a = 0; a < nb; a++) {
			const int x = 2 * a;
			const int z = 2 * b;
			const bool edge = (b == 0 && (p_mask & 1)) || (a == nb - 1 && (p_mask & 2)) || (b == nb - 1 && (p_mask & 4)) || (a == 0 && (p_mask & 8));
			if (!edge) {
				for (int qz = z; qz < z + 2; qz++) {
					for (int qx = x; qx < x + 2; qx++) {
						const int v00 = qz * row + qx, v10 = v00 + 1, v01 = v00 + row, v11 = v01 + 1;
						if (Math::abs(hv(qx, qz) - hv(qx + 1, qz + 1)) <= Math::abs(hv(qx + 1, qz) - hv(qx, qz + 1))) {
							r.push_back(v00);
							r.push_back(v10);
							r.push_back(v11);
							r.push_back(v01);
							r.push_back(v00);
							r.push_back(v11);
						} else {
							r.push_back(v00);
							r.push_back(v10);
							r.push_back(v01);
							r.push_back(v10);
							r.push_back(v11);
							r.push_back(v01);
						}
					}
				}
				continue;
			}
			const int c = (z + 1) * row + x + 1;
			int ring[8];
			int k = 0;
			ring[k++] = z * row + x;
			if (!(b == 0 && (p_mask & 1))) {
				ring[k++] = z * row + x + 1;
			}
			ring[k++] = z * row + x + 2;
			if (!(a == nb - 1 && (p_mask & 2))) {
				ring[k++] = (z + 1) * row + x + 2;
			}
			ring[k++] = (z + 2) * row + x + 2;
			if (!(b == nb - 1 && (p_mask & 4))) {
				ring[k++] = (z + 2) * row + x + 1;
			}
			ring[k++] = (z + 2) * row + x;
			if (!(a == 0 && (p_mask & 8))) {
				ring[k++] = (z + 1) * row + x;
			}
			for (int i = 0; i < k; i++) {
				r.push_back(ring[i]);
				r.push_back(ring[(i + 1) % k]);
				r.push_back(c);
			}
		}
	}
}

// Height range and, per level, the largest gap between that level's triangles and the level 0 heights under them,
// for the (chunk_quads + 1)^2 heights at p_h, rows p_stride apart. Safe on worker threads.
void Landscape3D::_measure(const float *p_h, int p_stride, float *r_error, float &r_min, float &r_max, int p_lattice, SteepCells *r_steep) const {
	constexpr int SC = STEEP_CELLS * STEEP_CELLS;
	float lo = 1e30f, hi = -1e30f;
	float step[SC] = {};
	float slo[4][SC], shi[4][SC];
	uint8_t face[SC] = {};
	for (int k = 0; k < 4; k++) {
		for (int i = 0; i < SC; i++) {
			slo[k][i] = 1e30f;
			shi[k][i] = -1e30f;
		}
	}
	const float run = float(p_lattice * spacing);
	const float face_step = 0.84f * run; // tan 40 degrees
	// A steep step's two ends into its side's range (falling toward +x: the face looks +x, side 0).
	auto steep_step = [&](int p_ci, float p_a, float p_b, int p_side) {
		face[p_ci] |= uint8_t(1 << p_side);
		slo[p_side][p_ci] = MIN(slo[p_side][p_ci], MIN(p_a, p_b));
		shi[p_side][p_ci] = MAX(shi[p_side][p_ci], MAX(p_a, p_b));
	};
	for (int z = 0; z <= chunk_quads; z += p_lattice) {
		const int sz = MIN(z * STEEP_CELLS / chunk_quads, STEEP_CELLS - 1);
		for (int x = 0; x <= chunk_quads; x += p_lattice) {
			const float h = p_h[z * p_stride + x];
			lo = MIN(lo, h);
			hi = MAX(hi, h);
			const int ci = sz * STEEP_CELLS + MIN(x * STEEP_CELLS / chunk_quads, STEEP_CELLS - 1);
			float &st = step[ci];
			if (x + p_lattice <= chunk_quads) {
				const float n = p_h[z * p_stride + x + p_lattice];
				st = MAX(st, Math::abs(n - h));
				if (Math::abs(n - h) > face_step) {
					steep_step(ci, h, n, n < h ? 0 : 1);
				}
			}
			if (z + p_lattice <= chunk_quads) {
				const float n = p_h[(z + p_lattice) * p_stride + x];
				st = MAX(st, Math::abs(n - h));
				if (Math::abs(n - h) > face_step) {
					steep_step(ci, h, n, n < h ? 2 : 3);
				}
			}
		}
	}
	r_min = lo;
	r_max = hi;
	if (r_steep) {
		const float span = MAX(hi - lo, 1e-6f);
		for (int i = 0; i < SC; i++) {
			r_steep->angle[i] = uint8_t(CLAMP(Math::ceil(Math::atan(step[i] / run) / float(Math::PI * 0.5) * 255.0f), 0.0f, 255.0f));
			r_steep->face[i] = face[i];
			for (int k = 0; k < 4; k++) {
				const bool any = slo[k][i] <= shi[k][i];
				r_steep->lo[k][i] = any ? uint8_t(CLAMP(Math::floor((slo[k][i] - lo) / span * 255.0f), 0.0f, 255.0f)) : 0;
				r_steep->hi[k][i] = any ? uint8_t(CLAMP(Math::ceil((shi[k][i] - lo) / span * 255.0f), 0.0f, 255.0f)) : 0;
			}
		}
	}
	r_error[0] = 0.0f;
	for (int l = 1; l < levels; l++) {
		const int s = 1 << l;
		if (s < p_lattice) {
			r_error[l] = 0.0f; // finer than the points given: not measured (the caller marks it unread)
			continue;
		}
		const LocalVector<MeasureTap> &taps = measure_taps[l][p_lattice == 4 ? 1 : 0];
		float err = r_error[l - 1];
		for (const MeasureTap &t : taps) {
			const float ha = p_h[t.vz[0] * p_stride + t.vx[0]];
			const float hb = p_h[t.vz[1] * p_stride + t.vx[1]];
			const float hc = p_h[t.vz[2] * p_stride + t.vx[2]];
			err = MAX(err, Math::abs(t.w[0] * ha + t.w[1] * hb + t.w[2] * hc - p_h[t.z * p_stride + t.x]));
		}
		r_error[l] = err;
	}
}

// The taps of _measure() at p_level on p_lattice: per triangle of the level, the points of its box on the lattice that
// lie in it (with the same tolerance), in the order _measure() visited them.
void Landscape3D::_build_measure_taps(int p_level, int p_lattice) {
	LocalVector<MeasureTap> &r = measure_taps[p_level][p_lattice == 4 ? 1 : 0];
	r.clear();
	const int s = 1 << p_level;
	if (p_level == 0 || s < p_lattice) {
		return;
	}
	const int row = (chunk_quads >> p_level) + 1;
	const LocalVector<int> &idx = indices[p_level][0];
	for (uint32_t t = 0; t + 2 < idx.size(); t += 3) {
		int px[3], pz[3];
		for (int v = 0; v < 3; v++) {
			px[v] = (idx[t + v] % row) * s;
			pz[v] = (idx[t + v] / row) * s;
		}
		const float den = float((pz[1] - pz[2]) * (px[0] - px[2]) + (px[2] - px[1]) * (pz[0] - pz[2]));
		if (den == 0.0f) {
			continue;
		}
		const int bx0 = MIN(px[0], MIN(px[1], px[2])), bx1 = MAX(px[0], MAX(px[1], px[2]));
		const int bz0 = MIN(pz[0], MIN(pz[1], pz[2])), bz1 = MAX(pz[0], MAX(pz[1], pz[2]));
		for (int z = bz0; z <= bz1; z += p_lattice) {
			for (int x = bx0; x <= bx1; x += p_lattice) {
				const float wa = float((pz[1] - pz[2]) * (x - px[2]) + (px[2] - px[1]) * (z - pz[2])) / den;
				const float wb = float((pz[2] - pz[0]) * (x - px[2]) + (px[0] - px[2]) * (z - pz[2])) / den;
				const float wc = 1.0f - wa - wb;
				if (wa < -1e-5f || wb < -1e-5f || wc < -1e-5f) {
					continue;
				}
				MeasureTap tap;
				tap.x = uint16_t(x);
				tap.z = uint16_t(z);
				for (int v = 0; v < 3; v++) {
					tap.vx[v] = uint16_t(px[v]);
					tap.vz[v] = uint16_t(pz[v]);
				}
				tap.w[0] = wa;
				tap.w[1] = wb;
				tap.w[2] = wc;
				r.push_back(tap);
			}
		}
	}
}

void Landscape3D::_measure_chunk(int p_cx, int p_cz) {
	Chunk &c = chunks[p_cz * cw + p_cx];
	if (paged && c.page.is_empty()) {
		// The 4 m points only: the levels finer than those are unread anyway.
		const int row = chunk_quads + 1;
		LocalVector<float> b;
		b.resize(row * row);
		for (int j = 0; j <= chunk_quads; j += 4) {
			for (int i = 0; i <= chunk_quads; i += 4) {
				b[j * row + i] = _coarse_h(p_cx * chunk_quads + i, p_cz * chunk_quads + j);
			}
		}
		_measure(b.ptr(), row, c.error, c.min_h, c.max_h, 4, &c.steep);
		return;
	}
	_measure(heights.ptr() + size_t(p_cz) * chunk_quads * gw + size_t(p_cx) * chunk_quads, gw, c.error, c.min_h, c.max_h, 1, &c.steep);
}

void Landscape3D::_measure_task(uint32_t p_index, void *p_userdata) {
	_measure_chunk(p_index % cw, p_index / cw);
}

// Mesh cache keys: the chunk's height generation, chunk index, level (3 bits), edge mask (9 bits: 4 coarser sides,
// cliff relief on, 4 sides whose neighbour has none).
/* Quadtree (docs/ideas/steep-ranges.md, "Large-world fix 1"; chunked LOD, Ulrich 2002) */

// A chunk whose heights (its lowest point, its holes) may have changed: the occluder works out its cells again.
void Landscape3D::_occ_mark(int p_chunk) {
	occluder_dirty = true;
	vt_heights_dirty = true;
	vt_ranges_stale = true;
	if (occ_chunk_marked.size() != chunks.size()) {
		occ_chunk_marked.resize_initialized(chunks.size());
	}
	if (!occ_chunk_marked[p_chunk]) {
		occ_chunk_marked[p_chunk] = 1;
		occ_dirty_chunks.push_back(p_chunk);
	}
}

void Landscape3D::_bump_chunk_gen(int p_chunk, float p_change) {
	chunks[p_chunk].gen++;
	chunks[p_chunk].vt_change = MAX(chunks[p_chunk].vt_change, p_change);
	_occ_mark(p_chunk);
	const int cx = p_chunk % cw, cz = p_chunk / cw;
	for (int d = 1; d <= tree_depth; d++) {
		Tile &tl = tiles[d][(cz >> d) * tile_w[d] + (cx >> d)];
		tl.gen++;
		tl.vt_change = MAX(tl.vt_change, p_change);
	}
}

Vector3 Landscape3D::_tile_corner(int p_depth, int p_index) const {
	const real_t size = real_t(chunk_quads << p_depth) * spacing;
	return Vector3(origin.x + (p_index % tile_w[p_depth]) * size, 0.0, origin.y + (p_index / tile_w[p_depth]) * size);
}

// The tile's own gap: its level's fan triangles against the reference grid's points under them (every 2^ref_level
// points: the streamed coarse grid, exact before any chunk is read in full). With the reference level's own error
// on top (cerr), that bounds the gap to every point (the triangle inequality through the reference surface).
void Landscape3D::_measure_tile(int p_depth, int p_index) {
	Tile &t = tiles[p_depth][p_index];
	if (!t.inside) {
		return;
	}
	t.geo = _tile_geo(p_depth, p_index, false);
}

// The tile's own gap. p_coarse: the reference points read straight from the 4 m grid (they are its points; on
// workers, where the chunks' pages may change under them), and stops early on block_cancel.
float Landscape3D::_tile_geo(int p_depth, int p_index, bool p_coarse) const {
	const int tl = levels - 1; // the index layout: a coarsest chunk's
	const int s = 1 << (tl + p_depth); // grid points between the tile's vertices
	const int r = 1 << ref_level;
	const int row = (chunk_quads >> tl) + 1;
	const int gx = (p_index % tile_w[p_depth]) * (chunk_quads << p_depth);
	const int gz = (p_index / tile_w[p_depth]) * (chunk_quads << p_depth);
	const LocalVector<int> &idx = indices[tl][0];
	auto at = [&](int p_x, int p_z) -> float {
		if (p_coarse) {
			const int x = CLAMP(p_x, 0, gw - 1), z = CLAMP(p_z, 0, gh - 1);
			return coarse[size_t(z >> 2) * cgw + (x >> 2)];
		}
		return _h(p_x, p_z);
	};
	float err = 0.0f;
	for (uint32_t k = 0; k + 2 < idx.size(); k += 3) {
		if (p_coarse && block_cancel.load(std::memory_order_relaxed)) {
			return 0.0f;
		}
		int px[3], pz[3];
		float ph[3];
		for (int v = 0; v < 3; v++) {
			px[v] = (idx[k + v] % row) * s;
			pz[v] = (idx[k + v] / row) * s;
			ph[v] = at(gx + px[v], gz + pz[v]);
		}
		const float den = float(int64_t(pz[1] - pz[2]) * (px[0] - px[2]) + int64_t(px[2] - px[1]) * (pz[0] - pz[2]));
		if (den == 0.0f) {
			continue;
		}
		const int bx0 = MIN(px[0], MIN(px[1], px[2])), bx1 = MAX(px[0], MAX(px[1], px[2]));
		const int bz0 = MIN(pz[0], MIN(pz[1], pz[2])), bz1 = MAX(pz[0], MAX(pz[1], pz[2]));
		for (int z = bz0; z <= bz1; z += r) {
			for (int x = bx0; x <= bx1; x += r) {
				const float wa = float(int64_t(pz[1] - pz[2]) * (x - px[2]) + int64_t(px[2] - px[1]) * (z - pz[2])) / den;
				const float wb = float(int64_t(pz[2] - pz[0]) * (x - px[2]) + int64_t(px[0] - px[2]) * (z - pz[2])) / den;
				const float wc = 1.0f - wa - wb;
				if (wa < -1e-5f || wb < -1e-5f || wc < -1e-5f) {
					continue;
				}
				err = MAX(err, Math::abs(wa * ph[0] + wb * ph[1] + wc * ph[2] - at(gx + x, gz + z)));
			}
		}
	}
	return err;
}

void Landscape3D::_tile_measure_task(uint32_t p_index, void *p_userdata) {
	const int d = int(reinterpret_cast<intptr_t>(p_userdata));
	_measure_tile(d, int(p_index));
}

// Tile depths over the chunk grid, each tile's height range, chunk errors and own gap. Errors only ever grow up the
// tree (a tile is no better than any tile inside it), so a tile is never drawn where a smaller one would split.
void Landscape3D::_build_tiles(bool p_defer_geo) {
	_cancel_tiles();
	tiles_pending = 0;
	for (int d = 0; d <= MAX_TREE_DEPTH; d++) {
		tiles[d].clear();
		tile_w[d] = tile_h[d] = 0;
	}
	tree_depth = 0;
	ref_level = MIN(COARSE, levels - 1);
	if (!lod_tree || levels < 2 || chunks.is_empty()) {
		return;
	}
	while (tree_depth < MAX_TREE_DEPTH && (((cw - 1) >> tree_depth) > 0 || ((ch - 1) >> tree_depth) > 0)) {
		tree_depth++;
	}
	WorkerThreadPool *pool = WorkerThreadPool::get_singleton();
	for (int d = 1; d <= tree_depth; d++) {
		tile_w[d] = ((cw - 1) >> d) + 1;
		tile_h[d] = ((ch - 1) >> d) + 1;
		tiles[d].resize(tile_w[d] * tile_h[d]);
		for (int tz = 0; tz < tile_h[d]; tz++) {
			for (int tx = 0; tx < tile_w[d]; tx++) {
				Tile &t = tiles[d][tz * tile_w[d] + tx];
				t = Tile();
				t.inside = ((tx + 1) << d) <= cw && ((tz + 1) << d) <= ch;
				if (p_defer_geo && t.inside) {
					t.geo_ready = false;
					tiles_pending++;
				}
			}
		}
		if (!p_defer_geo) {
			WorkerThreadPool::GroupID g = pool->add_template_group_task(this, &Landscape3D::_tile_measure_task, reinterpret_cast<void *>(intptr_t(d)), int(tiles[d].size()), -1, true, SNAME("Landscape3D tiles"));
			pool->wait_for_group_task_completion(g);
		}
	}
	tiles_scan = tiles_pending > 0;
	_aggregate_tiles();
}

void Landscape3D::_tile_job_task(uint32_t p_index, void *p_userdata) {
	TileJob &job = tile_jobs[p_index];
	if (block_cancel.load(std::memory_order_relaxed)) {
		return;
	}
	job.geo = _tile_geo(job.depth, job.index, true);
	job.done = !block_cancel.load(std::memory_order_relaxed);
}

// The pending tiles whose 4 m grid is all read in full, measured on workers (as the blocks are: all workers but one
// while the view reads nothing of its own).
void Landscape3D::_launch_tiles() {
	if (!tiles_scan || tile_group >= 0 || miss_group >= 0) {
		return;
	}
	tiles_scan = false;
	const int bx_n = (cgw + COARSE_BLOCK - 1) / COARSE_BLOCK;
	for (int d = 1; d <= tree_depth; d++) {
		for (int i = 0; i < int(tiles[d].size()); i++) {
			const Tile &t = tiles[d][i];
			if (t.geo_ready || !t.inside) {
				continue;
			}
			const int span = chunk_quads << d; // grid points a side
			const int gx0 = (i % tile_w[d]) * span, gz0 = (i / tile_w[d]) * span;
			const int bx0 = (gx0 >> 2) / COARSE_BLOCK, bx1 = (MIN(gx0 + span, gw - 1) >> 2) / COARSE_BLOCK;
			const int bz0 = (gz0 >> 2) / COARSE_BLOCK, bz1 = (MIN(gz0 + span, gh - 1) >> 2) / COARSE_BLOCK;
			bool exact = true;
			for (int bz = bz0; bz <= bz1 && exact; bz++) {
				for (int bx = bx0; bx <= bx1 && exact; bx++) {
					exact = block_exact[bz * bx_n + bx] != 0;
				}
			}
			if (exact) {
				TileJob job;
				job.depth = d;
				job.index = i;
				tile_jobs.push_back(job);
			}
		}
	}
	if (tile_jobs.is_empty()) {
		return;
	}
	const int threads = WorkerThreadPool::get_singleton()->get_thread_count();
	const bool idle = height_group < 0 && reread_pending.is_empty();
	tile_group = WorkerThreadPool::get_singleton()->add_template_group_task(this, &Landscape3D::_tile_job_task, (void *)nullptr, int(tile_jobs.size()), idle ? MAX(1, threads - 1) : 1, idle, SNAME("Landscape3D tile gaps"));
}

void Landscape3D::_finish_tiles() {
	if (tile_group < 0 || !WorkerThreadPool::get_singleton()->is_group_task_completed(tile_group)) {
		return;
	}
	WorkerThreadPool::get_singleton()->wait_for_group_task_completion(tile_group);
	tile_group = -1;
	for (const TileJob &job : tile_jobs) {
		if (job.done) {
			Tile &t = tiles[job.depth][job.index];
			t.geo = job.geo; // its own; the children's are added by _aggregate_tiles
			t.geo_ready = true;
			tiles_pending--;
		} else {
			tiles_scan = true; // stopped: measured again
		}
	}
	tile_jobs.clear();
	_aggregate_tiles();
	lods_dirty = true;
}

// Stops the tile measures (the 4 m grid is about to change); the tiles stay pending.
void Landscape3D::_cancel_tiles() {
	if (tile_group < 0) {
		return;
	}
	block_cancel.store(true);
	WorkerThreadPool::get_singleton()->wait_for_group_task_completion(tile_group);
	block_cancel.store(false);
	tile_group = -1;
	tile_jobs.clear();
	tiles_scan = tiles_pending > 0;
}

// The tiles' height ranges and errors from their children's, up the tree.
void Landscape3D::_aggregate_tiles() {
	for (int d = 1; d <= tree_depth; d++) {
		for (int tz = 0; tz < tile_h[d]; tz++) {
			for (int tx = 0; tx < tile_w[d]; tx++) {
				Tile &t = tiles[d][tz * tile_w[d] + tx];
				t.min_h = 1e30f;
				t.max_h = -1e30f;
				t.cerr = 0.0f;
				t.cmax = 0.0f;
				for (int k = 0; k < 4; k++) {
					const int cx = 2 * tx + (k & 1), cz = 2 * tz + (k >> 1);
					if (d == 1) {
						if (cx < cw && cz < ch) {
							const Chunk &c = chunks[cz * cw + cx];
							t.min_h = MIN(t.min_h, c.min_h);
							t.max_h = MAX(t.max_h, c.max_h);
							t.cerr = MAX(t.cerr, c.error[ref_level]);
							t.cmax = MAX(t.cmax, c.error[levels - 1]);
						}
					} else if (cx < tile_w[d - 1] && cz < tile_h[d - 1]) {
						const Tile &c = tiles[d - 1][cz * tile_w[d - 1] + cx];
						t.min_h = MIN(t.min_h, c.min_h);
						t.max_h = MAX(t.max_h, c.max_h);
						t.cerr = MAX(t.cerr, c.cerr);
						t.cmax = MAX(t.cmax, c.cmax);
						t.geo = MAX(t.geo, c.geo);
					}
				}
			}
		}
	}
}

// A chunk read in full: its height range and reference error up the tree.
void Landscape3D::_refresh_tile_stats(int p_chunk) {
	int cx = p_chunk % cw, cz = p_chunk / cw;
	for (int d = 1; d <= tree_depth; d++) {
		cx >>= 1;
		cz >>= 1;
		Tile &t = tiles[d][cz * tile_w[d] + cx];
		t.min_h = 1e30f;
		t.max_h = -1e30f;
		t.cerr = 0.0f;
		t.cmax = 0.0f;
		for (int k = 0; k < 4; k++) {
			const int x = 2 * cx + (k & 1), z = 2 * cz + (k >> 1);
			if (d == 1) {
				if (x < cw && z < ch) {
					const Chunk &c = chunks[z * cw + x];
					t.min_h = MIN(t.min_h, c.min_h);
					t.max_h = MAX(t.max_h, c.max_h);
					t.cerr = MAX(t.cerr, c.error[ref_level]);
					t.cmax = MAX(t.cmax, c.error[levels - 1]);
				}
			} else if (x < tile_w[d - 1] && z < tile_h[d - 1]) {
				const Tile &c = tiles[d - 1][z * tile_w[d - 1] + x];
				t.min_h = MIN(t.min_h, c.min_h);
				t.max_h = MAX(t.max_h, c.max_h);
				t.cerr = MAX(t.cerr, c.cerr);
				t.cmax = MAX(t.cmax, c.cmax);
			}
		}
	}
}

uint64_t Landscape3D::_tile_key(int p_depth, int p_index, int p_mask) const {
	return (uint64_t(1) << 63) | (uint64_t(tiles[p_depth][p_index].gen & 0x7FFFFFFF) << 32) | (uint64_t(p_depth) << 28) | (uint64_t(p_index & 0xFFFFFF) << 4) | uint64_t(p_mask & 15);
}

// A tile, or a batch: the 2^k x 2^k pieces at depth - k under the tile (k = 0: the tile itself), on one shared grid
// at the pieces' step. Each piece keeps the triangles it draws alone (its layout and edge mask), so seams and
// silhouettes are the same either way.
void Landscape3D::_build_tile_surface(MeshJob &r_job) const {
	const int a = r_job.depth;
	const int k = r_job.k;
	const int b = a - k;
	const int tl = levels - 1;
	const int s = 1 << (tl + b);
	const int n = chunk_quads >> tl;
	const int m = 1 << k;
	const int nn = n * m;
	const int row = nn + 1;
	const int gx = (r_job.tile % tile_w[a]) * (chunk_quads << a);
	const int gz = (r_job.tile / tile_w[a]) * (chunk_quads << a);
	PackedVector3Array verts;
	PackedVector3Array norms;
	verts.resize(row * row);
	norms.resize(row * row);
	Vector3 *vw_ = verts.ptrw();
	Vector3 *nw = norms.ptrw();
	for (int j = 0; j <= nn; j++) {
		for (int i = 0; i <= nn; i++) {
			const int x = gx + i * s;
			const int z = gz + j * s;
			// Past the source's last point (the grid is rounded up to whole chunks) the vertices fold onto the edge:
			// drawn out at the edge's height they stood as a flat plain beyond the map (a dry sheet past a sea edge).
			vw_[j * row + i] = Vector3((MIN(x, vw - 1) - gx) * spacing, _h(x, z), (MIN(z, vh - 1) - gz) * spacing);
			nw[j * row + i] = _normal(x, z);
		}
	}
	LocalVector<int> idx;
	PackedInt32Array ia;
	for (int pz = 0; pz < m; pz++) {
		for (int px = 0; px < m; px++) {
			const int mask = k == 0 ? r_job.mask : int(r_job.masks[pz * m + px]);
			_crease_indices_at(gx + px * (chunk_quads << b), gz + pz * (chunk_quads << b), s, tl, mask & 15, idx);
			const int base = int(ia.size());
			ia.resize(base + int(idx.size()));
			int *iw = ia.ptrw() + base;
			for (uint32_t v = 0; v < idx.size(); v++) {
				const int lz = idx[v] / (n + 1), lx = idx[v] % (n + 1);
				iw[v] = (pz * n + lz) * row + px * n + lx;
			}
		}
	}
	Array arrays;
	arrays.resize(RSE::ARRAY_MAX);
	arrays[RSE::ARRAY_VERTEX] = verts;
	arrays[RSE::ARRAY_NORMAL] = norms;
	arrays[RSE::ARRAY_INDEX] = ia;
	RS::get_singleton()->mesh_create_surface_data_from_arrays(&r_job.surface, RSE::PRIMITIVE_TRIANGLES, arrays);
	r_job.triangles = int(ia.size() / 3);
}

uint64_t Landscape3D::_draw_key(uint32_t p_id, int p_mask) const {
	const int k = int(p_id >> 28), d = int((p_id >> 24) & 15), ti = int(p_id & 0xFFFFFF);
	if (k == 0) {
		return _tile_key(d, ti, p_mask);
	}
	// A batch: its tile's height generation, which pieces, and their masks.
	const uint32_t seed = hash_murmur3_one_32(tiles[d][ti].gen, hash_murmur3_one_32(p_id));
	const uint8_t *ms = target_batch_masks.ptr() + p_mask;
	const uint32_t lo = hash_murmur3_buffer(ms, 1 << (2 * k), seed);
	const uint32_t hi = hash_murmur3_buffer(ms, 1 << (2 * k), seed ^ 0x5bd1e995u);
	const uint64_t key = (uint64_t(hi | 0x80000000u) << 32) | uint64_t(lo);
	return key == UINT64_MAX ? key - 1 : key;
}

void Landscape3D::_release_chunk(int p_chunk) {
	Chunk &c = chunks[p_chunk];
	_free_wall(c);
	if (c.instance.is_valid()) {
		RS::get_singleton()->free_rid(c.instance);
		c.instance = RID();
	}
	if (c.mesh_key != UINT64_MAX) {
		if (MeshEntry *e = meshes.getptr(c.mesh_key)) {
			e->users--;
			e->last_used = frame;
		}
		c.mesh_key = UINT64_MAX;
	}
	c.lod = target_lod[p_chunk];
	c.shade = PageShade();
}

// The material a ground instance draws with. TerrainMaterial3D eases its relief out with the main camera's distance, by
// less than a pixel at a time, so a kept sun shadow stays right as the camera moves: a motion bound of 0 says so (a
// caster whose vertex() reads the main camera is drawn again every frame otherwise). Any other shader is left unknown.
static void _set_ground_material(RID p_instance, const Ref<Material> &p_material) {
	RS *rs = RS::get_singleton();
	rs->instance_geometry_set_material_override(p_instance, p_material.is_valid() ? p_material->get_rid() : RID());
	const bool filtered = p_material.is_valid() && p_material->get_class_name() == StringName("TerrainMaterial3D");
	rs->instance_geometry_set_motion_bound(p_instance, filtered ? 0.0f : -1.0f);
}

void Landscape3D::_ensure_instance(RID &r_instance, const Vector3 &p_corner) {
	if (r_instance.is_valid() || !is_inside_tree() || get_world_3d().is_null()) {
		return;
	}
	RS *rs = RS::get_singleton();
	r_instance = rs->instance_create();
	rs->instance_set_scenario(r_instance, get_world_3d()->get_scenario());
	rs->instance_set_visible(r_instance, is_visible_in_tree());
	rs->instance_set_transform(r_instance, get_global_transform() * Transform3D(Basis(), p_corner));
	_set_ground_material(r_instance, material);
	rs->instance_geometry_set_cast_shadows_setting(r_instance, cast_shadows ? RSE::SHADOW_CASTING_SETTING_ON : RSE::SHADOW_CASTING_SETTING_OFF);
}

void Landscape3D::_free_tile_draws() {
	for (KeyValue<uint32_t, TileDraw> &kv : tile_draws) {
		if (kv.value.instance.is_valid()) {
			RS::get_singleton()->free_rid(kv.value.instance);
		}
		if (MeshEntry *e = meshes.getptr(kv.value.mesh_key)) {
			e->users--;
			e->last_used = frame;
		}
	}
	tile_draws.clear();
	shown_tiles.clear();
}

// Shows the target: chunks a tile covers drop their instance, the rest show their level; tiles no longer drawn go.
void Landscape3D::_apply_target() {
	// Chunks drawn last time and not now drop their instance (a tile draws them).
	for (int i : prev_drawn_chunks) {
		if (uint32_t(i) < drawn_flag.size() && !drawn_flag[i]) {
			_release_chunk(i);
		}
	}
	prev_drawn_chunks = drawn_chunks; // what is shown now
	for (int i : drawn_chunks) {
		if (uint32_t(i) < batched_flag.size() && batched_flag[i]) {
			_release_chunk(i); // a batch draws it
			continue;
		}
		Chunk &c = chunks[i];
		_ensure_instance(c.instance, Vector3(origin.x + (i % cw) * chunk_quads * spacing, 0.0, origin.y + (i / cw) * chunk_quads * spacing));
		_set_chunk_mesh(i, target_lod[i], target_mask[i]);
	}
	HashSet<uint32_t> keep;
	shown_tiles.clear();
	for (uint32_t k = 0; k < target_tiles.size(); k++) {
		const uint32_t id = target_tiles[k];
		const int bk = int(id >> 28), d = int((id >> 24) & 15), ti = int(id & 0xFFFFFF);
		keep.insert(id);
		// The tiles shown, alone or in a batch (a batch of chunks has none).
		if (bk == 0) {
			shown_tiles.insert(id);
		} else if (d - bk >= 1) {
			const int b = d - bk;
			const int x0 = (ti % tile_w[d]) << bk, z0 = (ti / tile_w[d]) << bk;
			for (int z = z0; z < z0 + (1 << bk); z++) {
				for (int x = x0; x < x0 + (1 << bk); x++) {
					shown_tiles.insert((uint32_t(b) << 24) | uint32_t(z * tile_w[b] + x));
				}
			}
		}
		TileDraw &td = tile_draws[id];
		_ensure_instance(td.instance, _tile_corner(d, ti));
		const uint64_t key = _draw_key(id, target_tile_masks[k]);
		if (key == td.mesh_key) {
			continue;
		}
		MeshEntry *e = meshes.getptr(key);
		if (!e) {
			MeshJob job;
			job.key = key;
			job.tile = ti;
			job.depth = d;
			job.k = bk;
			job.mask = target_tile_masks[k];
			if (bk > 0) {
				job.masks.resize(1 << (2 * bk));
				memcpy(job.masks.ptr(), target_batch_masks.ptr() + target_tile_masks[k], job.masks.size());
			}
			_build_tile_surface(job);
			mesh_builds_late++;
			MeshEntry entry;
			entry.mesh = RS::get_singleton()->mesh_create();
			RS::get_singleton()->mesh_set_cluster_lod(entry.mesh, true); // As _add_mesh_entry().
			_declare_motion(entry.mesh, job);
			RS::get_singleton()->mesh_add_surface(entry.mesh, job.surface);
			entry.triangles = job.triangles;
			meshes.insert(key, entry);
			mesh_builds++;
			e = meshes.getptr(key);
		}
		if (MeshEntry *old = meshes.getptr(td.mesh_key)) {
			old->users--;
			old->last_used = frame;
		}
		e->users++;
		e->last_used = frame;
		if (virtual_texture.is_valid()) {
			// As for a chunk (_set_chunk_mesh): a tile is off the reference grid by its own error.
			Tile &tl = tiles[d][ti];
			const real_t tsize = chunk_quads * spacing * real_t(1 << d);
			const Vector3 tc = _tile_corner(d, ti);
			virtual_texture->invalidate_geometry(Rect2(tc.x, tc.z, tsize, tsize).grow(spacing + MAX(cliff_relief, bank_relief)), MAX(tl.geo + tl.cerr, real_t(spacing * 0.25)) + tl.vt_change);
			tl.vt_change = 0.0f;
		}
		td.mesh_key = key;
		td.mask = target_tile_masks[k];
		if (bk > 0) {
			td.masks.resize(1 << (2 * bk));
			memcpy(td.masks.ptr(), target_batch_masks.ptr() + target_tile_masks[k], td.masks.size());
		}
		if (td.instance.is_valid()) {
			RS::get_singleton()->instance_set_base(td.instance, e->mesh);
		}
	}
	LocalVector<uint32_t> gone;
	for (KeyValue<uint32_t, TileDraw> &kv : tile_draws) {
		if (!keep.has(kv.key)) {
			gone.push_back(kv.key);
		}
	}
	for (uint32_t id : gone) {
		TileDraw &td = tile_draws[id];
		if (td.instance.is_valid()) {
			RS::get_singleton()->free_rid(td.instance);
		}
		if (MeshEntry *e = meshes.getptr(td.mesh_key)) {
			e->users--;
			e->last_used = frame;
		}
		tile_draws.erase(id);
	}
}

uint64_t Landscape3D::_mesh_key(int p_chunk, int p_level, int p_mask) const {
	// gen 23 bits, chunk 23, level 3, mask 14 (edges, cliff relief, breaklines); bit 63 is the tiles' own.
	return (uint64_t(chunks[p_chunk].gen & 0x7FFFFF) << 40) | (uint64_t(p_chunk & 0x7FFFFF) << 17) | (uint64_t(p_level) << 14) | uint64_t(p_mask & 0x3FFF);
}

// Vertex data of one chunk mesh, ready for the renderer. Reads only the grid and the indices, so it runs on worker
// threads while the main thread leaves both alone.
// Cliff relief (cliff_relief). A heightfield has no vertices on a face steeper than its spacing: a 30 m wall is one
// strip of stretched triangles, whatever the shader draws on it. So at the finest level the triangles of steep faces
// are refined where an edge spans more height than the spacing (red-green refinement: an edge is split by its own
// end points only, so the two triangles on it, in this chunk or the next, always agree and nothing cracks), and every
// vertex is pushed out along the face's horizontal normal by a rock relief: beds 3 m thick that stand proud or sit
// back (differential erosion of strata; ledges), staggered joint blocks along them, and roughness. Displacement along
// the normal is how REDengine 3 (Gollent 2014) and Frostbite (Widmark 2012) break up terrain cliffs. Sides whose
// neighbour is coarser keep their vertices and edges as they are, so the stitching there is untouched.
static inline float _lc_hash(int32_t a, int32_t b, int32_t c) {
	uint32_t h = uint32_t(a) * 0x8DA6B343u ^ uint32_t(b) * 0xD8163841u ^ uint32_t(c) * 0xCB1AB31Fu;
	h ^= h >> 13;
	h *= 0x5BD1E995u;
	h ^= h >> 15;
	return float(h & 0xFFFFFFu) / float(0xFFFFFF);
}

static inline float _lc_noise(const Vector3 &p) {
	const Vector3 i = p.floor();
	Vector3 f = p - i;
	f = f * f * (Vector3(3, 3, 3) - 2.0f * f);
	const int32_t x = int32_t(i.x), y = int32_t(i.y), z = int32_t(i.z);
	auto hh = [&](int dx, int dy, int dz) { return _lc_hash(x + dx, y + dy, z + dz + 7919); };
	const float a = Math::lerp(Math::lerp(hh(0, 0, 0), hh(1, 0, 0), float(f.x)), Math::lerp(hh(0, 1, 0), hh(1, 1, 0), float(f.x)), float(f.y));
	const float b = Math::lerp(Math::lerp(hh(0, 0, 1), hh(1, 0, 1), float(f.x)), Math::lerp(hh(0, 1, 1), hh(1, 1, 1), float(f.x)), float(f.y));
	return Math::lerp(a, b, float(f.z));
}

Vector3 Landscape3D::_normal_central(int p_x, int p_z) const {
	const real_t sx = 0.5f * (_h(p_x + 1, p_z) - _h(p_x - 1, p_z));
	const real_t sz = 0.5f * (_h(p_x, p_z + 1) - _h(p_x, p_z - 1));
	return Vector3(-sx, spacing, -sz).normalized();
}

Vector3 Landscape3D::_normal_central_at(real_t p_x, real_t p_z) const {
	const int x = int(Math::floor(p_x)), z = int(Math::floor(p_z));
	const real_t u = p_x - x, v = p_z - z;
	return (_normal_central(x, z) * (1 - u) * (1 - v) + _normal_central(x + 1, z) * u * (1 - v) + _normal_central(x, z + 1) * (1 - u) * v + _normal_central(x + 1, z + 1) * u * v).normalized();
}

Vector3 Landscape3D::_normal_at(real_t p_x, real_t p_z) const {
	const int x = int(Math::floor(p_x)), z = int(Math::floor(p_z));
	const real_t u = p_x - x, v = p_z - z;
	return (_normal(x, z) * (1 - u) * (1 - v) + _normal(x + 1, z) * u * (1 - v) + _normal(x, z + 1) * (1 - u) * v + _normal(x + 1, z + 1) * u * v).normalized();
}

// Metres out of the face (negative: back into it) at a point of the landscape's own space, before cliff_relief.
// Joint steps (the face's fracture as relief, not paint). A rock face breaks along regional joint sets, planes of one
// orientation over a whole outcrop at spacings of a metre or two that scatter about their mean (Priest 1993; Hencher
// 2015): a gently dipping set cuts the face into blocks stacked down it, a steep set strikes across them. Each block's
// top stands out as a lip and its face leans back under it to the joint below, so the sun lights the lips and the
// faces under them fall into shade; the blocks' steps differ from one to the next across the steep set (their joint
// traces). Going down a face the steps only ever stand out, so they never overhang; the lean back is held to 0.75 of
// what would (p_steep: the relief scale times the face's tan(slope)). In offset units, as _cliff_offset.
static inline float _lc_joint_amp(int32_t p_blk, int32_t p_col) {
	const float h = _lc_hash(p_blk, p_col, 71);
	const float on = _lc_hash(p_blk, p_col, 73) > 0.3f ? 1.0f : 0.25f; // some blocks barely step
	return (0.25f + 0.6f * h * h) * on;
}
float Landscape3D::_joint_offset(const Vector3 &p, real_t p_steep) {
	const float SD = 2.4f, SJ = 2.6f; // mean spacings, metres
	// The dipping set: 7 degrees, toward a fixed regional direction; the planes wander a little.
	const float sd = float(p.y + 0.1f * p.x - 0.07f * p.z) / SD + 0.35f * (_lc_noise(p * 0.15f + Vector3(4, 4, 4)) - 0.5f);
	// The steep set, struck at 37 degrees.
	const float sj = float(0.799f * p.x + 0.602f * p.z) / SJ + 0.3f * (_lc_noise(p * 0.2f + Vector3(9, 2, 6)) - 0.5f);
	const int32_t cd = int32_t(Math::floor(sd));
	const float fr = sd - float(cd);
	// Uneven spacing: about half the gaps hold one more joint at a place of their own.
	const float b = 0.3f + 0.4f * _lc_hash(cd, 61, 5);
	int32_t blk = cd * 2;
	float f = fr, T = SD;
	if (_lc_hash(cd, 67, 5) > 0.45f) {
		if (fr < b) {
			f = fr / b;
			T = b * SD;
		} else {
			f = (fr - b) / (1.0f - b);
			T = (1.0f - b) * SD;
			blk += 1;
		}
	}
	const int32_t cj = int32_t(Math::floor(sj));
	const float gj = sj - float(cj);
	const float dist = MIN(gj, 1.0f - gj) * SJ;
	const float seam = 0.5f * (1.0f - Math::smoothstep(0.0f, 0.6f, dist));
	const float steep = MAX(float(p_steep), 0.05f);
	auto amp = [&](int32_t p_b, float p_t) {
		return MIN(Math::lerp(_lc_joint_amp(p_b, cj), _lc_joint_amp(p_b, gj < 0.5f ? cj - 1 : cj + 1), seam), 0.75f * p_t / steep);
	};
	const float A = amp(blk, T);
	// The block above and its step. The step at a joint is drawn over a lip at least 0.6 m tall (two of the finest
	// vertex rows, as the beds' lips): a step cut sharp was sampled by the vertex grid where the dipping planes cross
	// its rows, so the mesh stood as a comb of teeth along a face (aliasing of a discontinuous displacement), dark
	// spikes under the path tracer's exact shadows.
	int32_t blk_up;
	float T_up;
	if (blk == cd * 2 && _lc_hash(cd, 67, 5) > 0.45f) {
		blk_up = blk + 1;
		T_up = (1.0f - b) * SD;
	} else {
		const float b_up = 0.3f + 0.4f * _lc_hash(cd + 1, 61, 5);
		blk_up = (cd + 1) * 2;
		T_up = _lc_hash(cd + 1, 67, 5) > 0.45f ? b_up * SD : SD;
	}
	const float A_up = amp(blk_up, T_up);
	const float r = MIN(MAX(0.6f, 1.2f * 0.5f * (A + A_up)), 0.45f * T);
	const float u = f * T;
	if (u <= T - r) {
		return A * (f - 0.5f);
	}
	const float t = (u - (T - r)) / r;
	return Math::lerp(A * ((T - r) / T - 0.5f), -0.5f * A_up, t * t * (3.0f - 2.0f * t));
}

float Landscape3D::_cliff_offset(const Vector3 &p, real_t p_steep, real_t p_relief, bool p_joints) const {
	// Beds as a real sequence draws them (bed thickness in stratified rock is near log-normal; resistant beds stand out
	// as ledges, weak ones weather back: differential erosion). Each 12 m unit holds 1 to 5 beds of uneven
	// thickness; most beds sit near flush, about one in four is a hard one standing proud, and each bed's ledge fades
	// and breaks along the face (every 10-30 m) so no stripe runs on unbroken. The step to the next bed is rounded over the
	// top of the lower bed (a lit lip, not a saw cut; at least two vertex rows so it does not alias).
	const real_t U = 12.0;
	const real_t yb = p.y + (_lc_noise(p * 0.05f) - 0.5f) * 4.0f + (_lc_noise(p * 0.013f + Vector3(5, 0, 2)) - 0.5f) * 10.0f;
	const int32_t unit = int32_t(Math::floor(yb / U));
	const real_t fu0 = yb - unit * U;
	const int nb = 1 + int(_lc_hash(unit, 21, 4) * 4.999f);
	float wsum = 0.0f, wb[5];
	for (int i = 0; i < nb; i++) {
		// Log-normal weights: a few thick beds and several thin ones.
		wb[i] = Math::exp(1.1f * (_lc_hash(unit, i, 17) + _lc_hash(unit, i, 19) - 1.0f) * 1.7f);
		wsum += wb[i];
	}
	int bi = 0;
	real_t lo = 0.0, T = U;
	for (int i = 0; i < nb; i++) {
		const real_t th = U * wb[i] / wsum;
		if (fu0 < lo + th || i == nb - 1) {
			bi = i;
			T = th;
			break;
		}
		lo += th;
	}
	const int32_t bed = unit * 8 + bi;
	const int32_t bed_up = bi + 1 < nb ? bed + 1 : (unit + 1) * 8;
	// The bed under this one and its thickness (the last bed of the unit below for the first).
	int32_t bed_dn = bed - 1;
	real_t T_dn = 0.0;
	if (bi > 0) {
		T_dn = U * wb[bi - 1] / wsum;
	} else {
		const int nb_dn = 1 + int(_lc_hash(unit - 1, 21, 4) * 4.999f);
		float ws_dn = 0.0f, wl = 0.0f;
		for (int i = 0; i < nb_dn; i++) {
			wl = Math::exp(1.1f * (_lc_hash(unit - 1, i, 17) + _lc_hash(unit - 1, i, 19) - 1.0f) * 1.7f);
			ws_dn += wl;
		}
		bed_dn = (unit - 1) * 8 + nb_dn - 1;
		T_dn = U * wl / ws_dn;
	}
	const real_t fy = fu0 - lo;
	const auto base = [](int32_t p_bed) {
		const float hard = _lc_hash(p_bed, 11, 3);
		return hard > 0.75f ? 0.6f + 1.4f * (hard - 0.75f) * 4.0f : (hard - 0.4f) * 0.9f;
	};
	// Along the face the ledge swells, thins and breaks off: the share of its base it stands out by here, 0 to 1.4.
	const auto swell = [&](int32_t p_bed) {
		const float run = _lc_noise(Vector3(p.x * 0.06f, float(p_bed) * 1.37f, p.z * 0.06f));
		return Math::smoothstep(0.4f, 0.7f, run) * (0.6f + 0.8f * run);
	};
	// Joints across the beds, 4.5 m apart and staggered bed to bed, each block a little forward or back. Blended
	// into the next bed's blocks over the same lip as the beds: switched at the bed's top, the blocks' 1.2 m steps
	// cut a slit along every bed boundary.
	const auto joint = [&](int32_t p_bed) {
		const real_t u = p.x * 0.8f + p.z * 0.6f + _lc_hash(p_bed, 5, 1) * 4.5f;
		const int32_t jb = int32_t(Math::floor(u / 4.5f));
		const real_t fu = u - jb * 4.5f;
		const float j0 = _lc_hash(p_bed, jb, 9) - 0.5f, j1 = _lc_hash(p_bed, jb + 1, 9) - 0.5f;
		const real_t tu = CLAMP((fu - 3.0f) / 1.5f, real_t(0.0), real_t(1.0));
		return 1.2f * Math::lerp(j0, j1, float(tu * tu * (3.0f - 2.0f * tu)));
	};
	const float a0 = base(bed) * swell(bed) + joint(bed);
	// The beds under and over it, without their swell: its noise is worked out below, only where their lip can reach.
	float a_dn = joint(bed_dn), a1 = joint(bed_up);
	const float base_dn = base(bed_dn), base_up = base(bed_up);
	// The step between two beds is rounded over a lip at least 1.2 times as tall as the step (in offset units), and
	// on a face of slope tan t with the relief scaled by k (p_steep = k tan t) tall enough that the step's steepest
	// part leans out no further than the face leans back (1.5 k d tan t / lip <= 1.1, the smoothstep's peak slope
	// 1.5 times its mean): steeper, the bed above overhangs the one below and its underside, facing the ground, is a
	// black slit under every ledge in raster (and the grid's columns fold through it). The lip sits in the top of the
	// lower bed; where that bed is too thin for it, the rest of the step carries on into the bottom of the bed above
	// (up to most of it), so the step keeps its slope instead of steepening into an overhang.
	const real_t steep = MIN(p_steep, real_t(6.0) * MAX(p_relief, real_t(0.0)));
	const auto lip_of = [&](real_t p_t, float p_d, real_t &r_low, real_t &r_up) {
		const real_t req = MAX(MIN(real_t(1.5), MAX(real_t(0.6), p_t * 0.5f)), MAX(real_t(1.2f * Math::abs(p_d)), real_t(2.6f) * steep * Math::abs(p_d)));
		r_low = MIN(p_t, req);
		r_up = req - r_low;
		return req;
	};
	// The highest lip a step from a0 can need, whatever the other bed's swell.
	const auto lip_most = [&](real_t p_t, float p_a, float p_base) {
		real_t low, up;
		return lip_of(p_t, MAX(Math::abs(a0 - p_a), Math::abs(a0 - p_a - 1.4f * p_base)), low, up);
	};
	float o = a0;
	if (fy < MIN(lip_most(T_dn, a_dn, base_dn) - T_dn, T * 0.9f)) {
		a_dn += base_dn * swell(bed_dn);
		// From the bed below: the part of its step that did not fit in its top.
		real_t lo_dn, up_dn;
		const real_t req = lip_of(T_dn, a0 - a_dn, lo_dn, up_dn);
		if (up_dn > 0.0) {
			const float carry = a_dn + (a0 - a_dn) * float(lo_dn / req);
			const real_t lip_up = MIN(up_dn, T * 0.9f);
			const real_t tb = CLAMP(fy / lip_up, real_t(0.0), real_t(1.0));
			o = Math::lerp(carry, a0, float(tb * tb * (3.0f - 2.0f * tb)));
		}
	}
	if (fy > T - lip_most(T, a1, base_up)) {
		a1 += base_up * swell(bed_up);
		// Toward the bed above, over the top of this one.
		real_t lip, up;
		const real_t req = lip_of(T, a1 - a0, lip, up);
		const float target = up > 0.0 ? a0 + (a1 - a0) * float(lip / req) : a1;
		const real_t ty = CLAMP((fy - (T - lip)) / lip, real_t(0.0), real_t(1.0));
		o = Math::lerp(o, target, float(ty * ty * (3.0f - 2.0f * ty)));
	}
	// Roughness.
	// On the steepest faces its bumps are drawn out 4 times down the fall line (flutes, as rain and frost groove a
	// steep wall): at full height their upper sides leaned out past the face and showed undersides as black slits.
	const Vector3 pf(p.x, p.y * 0.25f, p.z);
	const float fl = Math::smoothstep(0.25f, 0.7f, float(steep));
	const float even = fl < 1.0f ? 0.5f * (_lc_noise(p * 0.7f) - 0.5f) + 0.2f * (_lc_noise(p * 2.1f + Vector3(3, 1, 7)) - 0.5f) : 0.0f;
	const float drawn = fl > 0.0f ? 0.5f * (_lc_noise(pf * 0.7f) - 0.5f) + 0.2f * (_lc_noise(pf * 2.1f + Vector3(3, 1, 7)) - 0.5f) : 0.0f;
	o += Math::lerp(even, drawn, fl);
	if (p_joints) {
		o += _joint_offset(p, p_steep);
	}
	return o;
}

// Bank relief (bank_relief). Soil banks of 40 to 55 degrees do not keep beds and joints: they slump. Shallow slumps
// and translational slides leave a head scarp (a hollow under a step) and a toe lobe (a bulge) below it, bodies 5 to
// 20 m wide (Varnes 1978; Cruden and Varnes 1996; Highland and Bobrowsky 2008), with hummocks over them. Slump units 6 m
// tall run along the contour (height warped so no line stays level), each present over a stretch and broken off
// along the bank; the profile is zero at each unit's ends, so the field is continuous. Metres out of the bank.
float Landscape3D::_bank_offset(const Vector3 &p) const {
	const real_t U = 6.0;
	const real_t yb = p.y + (_lc_noise(p * 0.07f + Vector3(11, 3, 5)) - 0.5f) * 6.0f;
	const int32_t unit = int32_t(Math::floor(yb / U));
	const float t = float(yb / U - unit);
	const float strength = 0.4f + 0.6f * _lc_hash(unit, 31, 7);
	const float run = _lc_noise(Vector3(p.x * 0.09f, float(unit) * 1.71f, p.z * 0.09f));
	const float amp = strength * Math::smoothstep(0.35f, 0.65f, run);
	const float tl = (t - 0.25f) / 0.17f, ts = (t - 0.78f) / 0.12f;
	const float lobe = Math::exp(-tl * tl);
	const float scarp = Math::exp(-ts * ts);
	const float ends = Math::smoothstep(0.0f, 0.1f, t) * (1.0f - Math::smoothstep(0.9f, 1.0f, t));
	float o = amp * (0.9f * lobe - scarp) * ends;
	// Hummocks.
	o += 0.35f * (_lc_noise(p * 0.35f + Vector3(2, 9, 4)) - 0.5f) + 0.15f * (_lc_noise(p * 1.1f + Vector3(7, 2, 8)) - 0.5f);
	return o;
}

Vector2 Landscape3D::_relief_weights(const Vector3 &n) {
	// Cliffs past about 50 degrees, full past about 62; banks from about 40 (full by 50), handing over to the cliff.
	const real_t wc = 1.0f - CLAMP((n.y - 0.47f) / (0.64f - 0.47f), real_t(0.0), real_t(1.0));
	const real_t wb = 1.0f - CLAMP((n.y - 0.643f) / (0.766f - 0.643f), real_t(0.0), real_t(1.0));
	const real_t cs = wc * wc * (3.0f - 2.0f * wc);
	const real_t bs = wb * wb * (3.0f - 2.0f * wb);
	return Vector2(cs, bs * (1.0f - cs));
}

// The relief's weights at a grid point, tent-filtered over 1.5 times the relief's reach either way. Pushed out by w d,
// the surface folds where d dw/ds < -1 across the face, and the weights went from cliff to none within one cell at a
// sharp cliff foot (the slope eases from 62 to 50 degrees in a metre there): a fold along the foot drawn as black
// dashes. Spread over some 10 m (relief 1 m), the fade's slope stays under a sixth of the reach's.
// None on soil an edit turned over: ledges and slumps are what weather does to a face over years, and a fresh crater's
// wall is loose soil.
Vector2 Landscape3D::_relief_weights_at(real_t p_fx, real_t p_fz) const {
	const real_t unturned = 1.0 - Math::smoothstep(real_t(0.0), real_t(0.5), _marks_at_local(p_fx, p_fz).x);
	if (unturned <= 0.0) {
		return Vector2();
	}
	const real_t r = 1.5f * 3.5f * MAX(cliff_relief, bank_relief) / spacing * 0.5f; // cells between taps
	if (r < 0.25f) {
		return _relief_weights(_normal_at(p_fx, p_fz)) * unturned;
	}
	// 3 x 3 taps 2 r apart (a [1 2 1] tent): the same reach as 5 x 5 r apart for a third of the reads (relief_at is
	// read per plant and stone).
	static const real_t tent[3] = { 1.0f, 2.0f, 1.0f };
	Vector2 w;
	for (int j = 0; j < 3; j++) {
		for (int i = 0; i < 3; i++) {
			const real_t fx = CLAMP(p_fx + (i - 1) * 2.0f * r, real_t(0.0), real_t(gw - 1));
			const real_t fz = CLAMP(p_fz + (j - 1) * 2.0f * r, real_t(0.0), real_t(gh - 1));
			w += _relief_weights(_normal_at(fx, fz)) * (tent[i] * tent[j]);
		}
	}
	return w * (unturned / 16.0f);
}

// The relief's scale where the slope's horizontal normal converges or spreads in plan (a gully's inside, a spur's
// nose). Pushed out along that normal by d, a contour's length scales by 1 + d k, k the plan divergence of the unit
// horizontal normal (1 / the contour's radius); past -1 the surface folds through itself and shows its back faces as
// black slits and pockets in a tight gully or behind a spur. Relief here reaches about 3.5 times cliff_relief either
// way, so it is scaled to keep 1 + d k above 0.3 (displacement mapping's self-intersection bound; the same limit an
// offset curve keeps to stay simple: d under the radius of curvature).
real_t Landscape3D::_relief_fold_scale(real_t p_x, real_t p_z) const {
	const real_t reach = 3.5f * MAX(cliff_relief, bank_relief);
	if (reach <= 0.0) {
		return 1.0;
	}
	const auto unit_m = [&](real_t x, real_t z) {
		const Vector3 n = _normal_at(x, z);
		const Vector2 m(n.x, n.z);
		const real_t l = m.length();
		return l < 1e-4f ? Vector2() : m / l;
	};
	const real_t k = (unit_m(p_x + 1.0f, p_z).x - unit_m(p_x - 1.0f, p_z).x + unit_m(p_x, p_z + 1.0f).y - unit_m(p_x, p_z - 1.0f).y) / (2.0f * spacing);
	return MIN(real_t(1.0), real_t(0.7f) / (reach * Math::abs(k) + real_t(1e-6f)));
}

// The cliff relief's scale at a point, k, eased where the beds' offset changes too fast with height for the face:
// pushed out by k o(y) on a face of slope tan t, the surface overhangs where k |do/dy| tan t > 1, and the underside
// of every such step (most often a thin bed between two others, too thin for the lip rule in _cliff_offset to round
// the step over) drew as a black slit, or on a gully's steep banks as tall shards. The steepest change of o over
// 2 m above and below (sampled every 0.4 m, tapered with distance so the scale varies slowly) sets k no higher than 0.8 / (tan t max |o'|).
// A function of the position only, so chunks agree on shared vertices; the meshes hand it to the material in CUSTOM0.
real_t Landscape3D::_cliff_scale(const Vector3 &p, real_t p_k, real_t p_tan) const {
	if (p_k <= 0.0) {
		return 0.0;
	}
	return MIN(p_k, _cliff_scale_limit(p, p_tan));
}

real_t Landscape3D::_cliff_scale_limit(const Vector3 &p, real_t p_tan) const {
	const real_t tn = MIN(p_tan, real_t(6.0));
	// Down the surface's own fall line: outward along the slope's horizontal normal m by 0.4 / tn while 0.4 m down, so
	// the offset's change across the face (its noise and joints) counts with its change in height: the surface folds
	// where 1 + k do/ds < 0, s the distance across the face in plan.
	const Vector3 nh = _normal_at((p.x - origin.x) / spacing, (p.z - origin.y) / spacing);
	const Vector2 mh = Vector2(nh.x, nh.z).normalized();
	const Vector3 step(mh.x * 0.4f / MAX(tn, real_t(0.1)), -0.4f, mh.y * 0.4f / MAX(tn, real_t(0.1)));
	// Over 2 m either way, each step's slope weighed down with its distance (a tent): with a plain window the scale
	// dropped by two thirds within 10 cm where a bed's step came into reach, itself a fold (black dashes along a
	// cliff's foot); tapered, it eases in as the step nears.
	real_t prev = 0.0, g = 0.0;
	for (int i = -5; i <= 5; i++) {
		const Vector3 q = p + step * real_t(i);
		// Without the joint steps: their lean back keeps within its own share by itself (_joint_offset).
		const real_t o = _cliff_offset(q, cliff_relief * tn, cliff_relief, false);
		if (i > -5) {
			// Only a fall in the offset going down and out folds: a step out (a joint's lip) is safe however sharp.
			g = MAX(g, MAX(prev - o, real_t(0.0)) / 0.4f * (1.0f - Math::abs(real_t(i) - 0.5f) / 5.5f));
		}
		prev = o;
	}
	return real_t(0.8) / MAX(tn * g, real_t(1e-4));
}

// The bank relief's scale at a point, as _cliff_scale for the cliffs: a slump's head scarp falls 0.4 to 1 of its
// amplitude over some 0.7 m of height, and on a bank of 50 degrees or past (the hand-over to a cliff, a gully's
// side) the scarp's foot then overhangs: black dashes along a cliff's foot and shards on a gully's banks, with the
// cliff relief off too. The steepest change of the offset over 1.2 m above and below sets the scale no higher than
// 0.6 / (tan t max |o'|) (less than the cliff's 0.8: where both weigh in, their slopes add).
real_t Landscape3D::_bank_scale(const Vector3 &p, real_t p_k, real_t p_tan) const {
	if (p_k <= 0.0) {
		return 0.0;
	}
	return MIN(p_k, _bank_scale_limit(p, p_tan));
}

real_t Landscape3D::_bank_scale_limit(const Vector3 &p, real_t p_tan) const {
	const real_t tn = MIN(p_tan, real_t(6.0));
	// Down the surface's own fall line: outward along the slope's horizontal normal m by 0.4 / tn while 0.4 m down, so
	// the offset's change across the face (its noise and joints) counts with its change in height: the surface folds
	// where 1 + k do/ds < 0, s the distance across the face in plan.
	const Vector3 nh = _normal_at((p.x - origin.x) / spacing, (p.z - origin.y) / spacing);
	const Vector2 mh = Vector2(nh.x, nh.z).normalized();
	const Vector3 step(mh.x * 0.4f / MAX(tn, real_t(0.1)), -0.4f, mh.y * 0.4f / MAX(tn, real_t(0.1)));
	// Over 2 m either way, each step's slope weighed down with its distance (a tent): with a plain window the scale
	// dropped by two thirds within 10 cm where a bed's step came into reach, itself a fold (black dashes along a
	// cliff's foot); tapered, it eases in as the step nears.
	real_t prev = 0.0, g = 0.0;
	for (int i = -5; i <= 5; i++) {
		const Vector3 q = p + step * real_t(i);
		const real_t o = _bank_offset(q);
		if (i > -5) {
			// Only a fall in the offset going down and out folds: a step out (a joint's lip) is safe however sharp.
			g = MAX(g, MAX(prev - o, real_t(0.0)) / 0.4f * (1.0f - Math::abs(real_t(i) - 0.5f) / 5.5f));
		}
		prev = o;
	}
	return real_t(0.6) / MAX(tn * g, real_t(1e-4));
}

// The displaced point for a point on the heightfield surface (landscape space).
Vector3 Landscape3D::_cliff_point(const Vector3 &p, real_t p_weight_scale) const {
	ReliefFrame frame;
	return _cliff_point_framed(p, p_weight_scale, frame);
}

void Landscape3D::_relief_frame_weights(real_t p_fx, real_t p_fz, ReliefFrame &r_frame) const {
	if (!r_frame.has_w) {
		r_frame.w = _relief_weights_at(p_fx, p_fz);
		r_frame.fold = _relief_fold_scale(p_fx, p_fz);
		r_frame.has_w = true;
	}
}

// As _cliff_point, keeping what it read at the point in r_frame (and reading only what r_frame lacks), so the mesh
// build's other reads at a vertex (its CUSTOM channels) come from the same values instead of a second evaluation.
// The cliff kit's recess: where a stone field stands rock pillars as the wall of a steep face, the drawn face steps
// back under them, so the pillars are the visible wall (Far Cry 5's cliff meshes over a recessed heightfield). The
// provider answers at a point of the drawn, unrecessed face; the point moves back along the face's horizontal normal.
Vector3 Landscape3D::_recessed(const Vector3 &p_c, const Vector3 &p_n, real_t p_keep, real_t *r_share) const {
	if (r_share) {
		*r_share = 0.0;
	}
	if (!recess_on || p_keep <= 0.0) {
		return p_c;
	}
	const real_t ml = Vector2(p_n.x, p_n.z).length();
	if (ml < 1e-4f) {
		return p_c;
	}
	// Along the pillar's own outward normal (WorldGround.recess_vector_at), not the face's: on a fluted face the
	// flanks' normals point sideways, and a step along them left the ridges standing in front of the pillars.
	const Vector4 r = WorldContracts::ground()->recess_vector_at(recess_xform.xform(p_c));
	if (!(r.w > 0.0f)) {
		return p_c;
	}
	if (r_share) {
		*r_share = r.w;
	}
	return p_c + recess_xform.basis.inverse().xform(Vector3(r.x, r.y, r.z)) * p_keep; // (the full inverse: the placement may scale)
}

Vector3 Landscape3D::_cliff_point_framed(const Vector3 &p, real_t p_weight_scale, ReliefFrame &r_frame) const {
	const real_t fx = (p.x - origin.x) / spacing, fz = (p.z - origin.y) / spacing;
	if (!r_frame.has_n) {
		r_frame.n = _normal_at(fx, fz);
		r_frame.ml = Vector2(r_frame.n.x, r_frame.n.z).length();
		r_frame.has_n = true;
	}
	const Vector3 n = r_frame.n;
	const Vector2 m(n.x, n.z);
	const real_t ml = r_frame.ml;
	if (ml < 1e-4f || p_weight_scale <= 0.0) {
		return p;
	}
	_relief_frame_weights(fx, fz, r_frame);
	const Vector2 w = r_frame.w * (p_weight_scale * r_frame.fold);
	real_t d = 0.0;
	if (w.x > 0.0 && cliff_relief > 0.0) {
		const real_t tn = ml / MAX(n.y, real_t(1e-3));
		if (r_frame.cliff_limit < 0.0) {
			r_frame.cliff_limit = _cliff_scale_limit(p, tn);
		}
		const real_t k = MIN(cliff_relief * w.x, r_frame.cliff_limit); // _cliff_scale (its p_k is over 0 here)
		d += k * _cliff_offset(p, cliff_relief * tn, cliff_relief, false); // the lip rule at the full scale, as _cliff_scale measured it
		// The joint steps at the face's own scale: they never overhang, so the easing for the rest leaves them be.
		d += cliff_relief * w.x * _joint_offset(p, cliff_relief * tn);
	}
	if (w.y > 0.0 && bank_relief > 0.0) {
		if (r_frame.bank_limit < 0.0) {
			r_frame.bank_limit = _bank_scale_limit(p, ml / MAX(n.y, real_t(1e-3)));
		}
		d += MIN(bank_relief * w.y, r_frame.bank_limit) * _bank_offset(p); // _bank_scale
	}
	return p + Vector3(m.x / ml, 0.0, m.y / ml) * d;
}

Vector3 Landscape3D::get_cliff_point(const Vector3 &p_global_position) const {
	// Where the drawn surface is over a point of the heightfield surface (global space): the point itself unless
	// cliff_relief pushes it out of or into a steep face. For water laid on a face (falls, sheets).
	RWLockRead hl(heights_lock);
	if ((cliff_relief <= 0.0 && bank_relief <= 0.0) || !_has_heights()) {
		return p_global_position;
	}
	const Transform3D xf = is_inside_tree() ? get_global_transform() : Transform3D();
	return xf.xform(_cliff_point(xf.affine_inverse().xform(p_global_position), 1.0));
}

void Landscape3D::_build_cliff_surface(MeshJob &r_job) const {
	const int cx = r_job.chunk % cw;
	const int cz = r_job.chunk / cw;
	const int n = chunk_quads;
	const int row = n + 1;
	const Vector3 corner(origin.x + cx * chunk_quads * spacing, 0.0, origin.y + cz * chunk_quads * spacing);
	// The grid normals the relief reads (LandscapeNormalCache), over the chunk and the reach of the face weights' tent
	// (two taps of 1.5 times the relief's reach either way) and the fold scale's and bilinear reads past it.
	LandscapeNormalCache normal_cache;
	{
		const int margin = int(Math::ceil(2.0 * 1.5f * 3.5f * MAX(cliff_relief, bank_relief) / spacing * 0.5f)) + 4;
		normal_cache.owner = this;
		normal_cache.x0 = cx * chunk_quads - margin;
		normal_cache.z0 = cz * chunk_quads - margin;
		normal_cache.w = chunk_quads + 1 + 2 * margin;
		normal_cache.h = chunk_quads + 1 + 2 * margin;
		normal_cache.normals.resize(normal_cache.w * normal_cache.h);
		normal_cache.has.resize(normal_cache.w * normal_cache.h);
		memset(normal_cache.has.ptr(), 0, normal_cache.has.size());
	}
	struct NormalCacheScope {
		LandscapeNormalCache *prev;
		explicit NormalCacheScope(LandscapeNormalCache *p_cache) {
			prev = landscape_normal_cache;
			landscape_normal_cache = p_cache;
		}
		~NormalCacheScope() { landscape_normal_cache = prev; }
	} normal_cache_scope(&normal_cache);
	LocalVector<Vector3> base; // landscape space
	LocalVector<real_t> keep; // 1 = free to move, 0 = on a side stitched to a coarser neighbour
	base.resize(row * row);
	keep.resize(row * row);
	for (int j = 0; j <= n; j++) {
		for (int i = 0; i <= n; i++) {
			const int x = cx * chunk_quads + i, z = cz * chunk_quads + j;
			base[j * row + i] = Vector3(origin.x + MIN(x, vw - 1) * spacing, _h(x, z), origin.y + MIN(z, vh - 1) * spacing); // folded onto the edge past the source
			keep[j * row + i] = 0.0; // set below from the position
		}
	}
	// 1 = free to move, 0 on a side stitched to a coarser neighbour (or one without relief), easing in over the
	// three cells in from it: a step from no relief on the side's row to full relief on the next drew a strip
	// along the chunk's side that leaned out or in by the whole offset in one cell, its underside a long black slit.
	const int keep_fm = r_job.mask | (r_job.mask >> 5);
	auto keep_at = [&](const Vector3 &q) -> real_t {
		const real_t u = (q.x - corner.x) / spacing, v = (q.z - corner.z) / spacing;
		real_t d = 1e9;
		if (keep_fm & 1) {
			d = MIN(d, v);
		}
		if (keep_fm & 2) {
			d = MIN(d, real_t(n) - u);
		}
		if (keep_fm & 4) {
			d = MIN(d, real_t(n) - v);
		}
		if (keep_fm & 8) {
			d = MIN(d, u);
		}
		const real_t t = CLAMP(d / 3.0f, real_t(0.0), real_t(1.0));
		return t * t * (3.0f - 2.0f * t);
	};
	for (uint32_t i = 0; i < base.size(); i++) {
		keep[i] = keep_at(base[i]);
	}
	auto on_fixed_side = [&](const Vector3 &a, const Vector3 &b) {
		const real_t x0 = corner.x, x1 = corner.x + n * spacing, z0 = corner.z, z1 = corner.z + n * spacing;
		const real_t e = spacing * 1e-3f;
		const int fm = r_job.mask | (r_job.mask >> 5);
		return ((fm & 1) && Math::abs(a.z - z0) < e && Math::abs(b.z - z0) < e) || ((fm & 2) && Math::abs(a.x - x1) < e && Math::abs(b.x - x1) < e) || ((fm & 4) && Math::abs(a.z - z1) < e && Math::abs(b.z - z1) < e) || ((fm & 8) && Math::abs(a.x - x0) < e && Math::abs(b.x - x0) < e);
	};
	// Displacement of each vertex (from its position only, so both chunks on an edge agree), read once.
	LocalVector<Vector3> disp;
	LocalVector<uint8_t> has_disp;
	disp.resize(base.size());
	has_disp.resize(base.size());
	memset(has_disp.ptr(), 0, has_disp.size());
	auto disp_of = [&](int a) -> Vector3 {
		if (!has_disp[a]) {
			disp[a] = _recessed(_cliff_point(base[a], 1.0), _normal_at((base[a].x - origin.x) / spacing, (base[a].z - origin.y) / spacing), 1.0) - base[a];
			has_disp[a] = 1;
		}
		return disp[a];
	};
	// Along a face the relief steps at each ledge's lip and each joint: an edge is split too where the relief at its
	// middle strays from the straight line between its ends (error-driven tessellation of a displacement, as adaptive
	// displacement mapping does, Moreton 2001; Nießner et al. 2016), so a lip and the shadow it casts follow vertices
	// placed along it instead of zig-zagging across the triangles.
	// An edge is shared by two triangles (and tested again at each depth it stays whole): the test runs once per edge,
	// and the displacement of its middle is kept for the vertex a split puts there (the same point).
	HashMap<uint64_t, uint8_t> split_done;
	HashMap<uint64_t, Vector3> mid_disp;
	auto edge_key = [](int a, int b) -> uint64_t {
		return a < b ? (uint64_t(a) << 32 | uint32_t(b)) : (uint64_t(b) << 32 | uint32_t(a));
	};
	auto split_test = [&](int a, int b) -> bool {
		if (on_fixed_side(base[a], base[b])) {
			return false;
		}
		const real_t dy = Math::abs(base[a].y - base[b].y);
		if (dy > 1.0f * spacing) {
			return true;
		}
		if (Vector2(base[a].x - base[b].x, base[a].z - base[b].z).length() < 0.3f * spacing && dy < 0.3f * spacing) {
			return false;
		}
		const Vector3 da = disp_of(a), db = disp_of(b);
		if (da.is_zero_approx() && db.is_zero_approx()) {
			return false;
		}
		const Vector3 pm = (base[a] + base[b]) * 0.5f;
		const Vector3 dm = _recessed(_cliff_point(pm, 1.0), _normal_at((pm.x - origin.x) / spacing, (pm.z - origin.y) / spacing), 1.0) - pm;
		mid_disp.insert(edge_key(a, b), dm);
		return (dm - (da + db) * 0.5f).length() > 0.08f;
	};
	auto split = [&](int a, int b) -> bool {
		const uint64_t k = edge_key(a, b);
		if (const uint8_t *f = split_done.getptr(k)) {
			return *f != 0;
		}
		const bool s = split_test(a, b);
		split_done.insert(k, s ? 1 : 0);
		return s;
	};
	HashMap<uint64_t, int> mids;
	auto mid = [&](int a, int b) -> int {
		const uint64_t k = edge_key(a, b);
		if (const int *f = mids.getptr(k)) {
			return *f;
		}
		const int id = int(base.size());
		base.push_back((base[a] + base[b]) * 0.5f);
		keep.push_back(keep_at((base[a] + base[b]) * 0.5f));
		const Vector3 *dm = mid_disp.getptr(k);
		disp.push_back(dm ? *dm : Vector3());
		has_disp.push_back(dm ? 1 : 0);
		mids.insert(k, id);
		return id;
	};
	LocalVector<int> tris;
	struct T {
		int a, b, c, depth;
	};
	LocalVector<T> stack;
	LocalVector<int> idx;
	_crease_indices(cx, cz, 0, r_job.mask & 15, idx);
	const LocalVector<uint8_t> *hl = chunk_holes.getptr(r_job.chunk);
	for (uint32_t t = 0; t < idx.size(); t += 3) {
		if ((t & 63) == 0 && mesh_cancel.load(std::memory_order_relaxed)) {
			return; // dropped (_cancel_meshes): not kept
		}
		if (hl && _hole_tri(hl, 0, idx[t], idx[t + 1], idx[t + 2])) {
			continue; // a hole: refinement splits edges by their end points only, so the neighbours are unaffected
		}
		stack.push_back({ idx[t], idx[t + 1], idx[t + 2], 0 });
		while (!stack.is_empty()) {
			const T tr = stack[stack.size() - 1];
			stack.remove_at(stack.size() - 1);
			int v[3] = { tr.a, tr.b, tr.c };
			bool s[3] = { false, false, false };
			int cnt = 0;
			if (tr.depth < 6) {
				for (int e = 0; e < 3; e++) {
					s[e] = split(v[e], v[(e + 1) % 3]);
					cnt += s[e] ? 1 : 0;
				}
			}
			if (cnt == 0) {
				tris.push_back(v[0]);
				tris.push_back(v[1]);
				tris.push_back(v[2]);
				continue;
			}
			const int d = tr.depth + 1;
			if (cnt == 3) {
				const int ab = mid(v[0], v[1]), bc = mid(v[1], v[2]), ca = mid(v[2], v[0]);
				stack.push_back({ v[0], ab, ca, d });
				stack.push_back({ ab, v[1], bc, d });
				stack.push_back({ ca, bc, v[2], d });
				stack.push_back({ ab, bc, ca, d });
				continue;
			}
			// Rotate so the split edges start at the first: one split edge is v0-v1, two are v0-v1 and v1-v2.
			int r = 0;
			if (cnt == 1) {
				r = s[0] ? 0 : (s[1] ? 1 : 2);
			} else {
				r = !s[2] ? 0 : (!s[0] ? 1 : 2);
			}
			const int a = v[r], b = v[(r + 1) % 3], c = v[(r + 2) % 3];
			if (cnt == 1) {
				const int m = mid(a, b);
				stack.push_back({ a, m, c, d });
				stack.push_back({ m, b, c, d });
			} else {
				const int ab = mid(a, b), bc = mid(b, c);
				stack.push_back({ ab, b, bc, d });
				stack.push_back({ a, ab, bc, d });
				stack.push_back({ a, bc, c, d });
			}
		}
	}
	// Close the T junctions: a triangle at the depth cap keeps whole an edge its shallower neighbour split, and the
	// split's middle vertex, displaced, opened a crack in the face there (a black slit at the foot of a wall). Every
	// triangle is cut at each midpoint its edges carry, down to the finest (the mids are final now), so the mesh is
	// conforming.
	{
		LocalVector<int> conf;
		conf.reserve(tris.size());
		LocalVector<int> todo;
		for (uint32_t t = 0; t < tris.size(); t += 3) {
			todo.push_back(tris[t]);
			todo.push_back(tris[t + 1]);
			todo.push_back(tris[t + 2]);
			while (!todo.is_empty()) {
				const int c2 = todo[todo.size() - 1], b2 = todo[todo.size() - 2], a2 = todo[todo.size() - 3];
				todo.resize(todo.size() - 3);
				const int v[3] = { a2, b2, c2 };
				bool cut = false;
				for (int e = 0; e < 3 && !cut; e++) {
					const int a = v[e], b = v[(e + 1) % 3], c = v[(e + 2) % 3];
					const uint64_t k = a < b ? (uint64_t(a) << 32 | uint32_t(b)) : (uint64_t(b) << 32 | uint32_t(a));
					if (const int *m = mids.getptr(k)) {
						todo.push_back(a);
						todo.push_back(*m);
						todo.push_back(c);
						todo.push_back(*m);
						todo.push_back(b);
						todo.push_back(c);
						cut = true;
					}
				}
				if (!cut) {
					conf.push_back(a2);
					conf.push_back(b2);
					conf.push_back(c2);
				}
			}
		}
		tris = conf;
	}
	// Displace, and the normal from the displaced surface around each point (seamless: it reads positions only).
	PackedVector3Array verts;
	PackedVector3Array norms;
	// For the material's per-pixel relief normal (TerrainMaterial3D, cliff relief): CUSTOM0 the undisplaced point in
	// landscape space and the displacement scale (cliff_relief times the face weight), CUSTOM1 the heightfield normal.
	// Both are linear over each triangle of the undisplaced surface, so the pixel gets them exactly; the vertex
	// normals below only light what the triangles can carry, and the ledges' edges came out saw-toothed.
	PackedFloat32Array cus0, cus1;
	verts.resize(base.size());
	norms.resize(base.size());
	cus0.resize(base.size() * 4);
	cus1.resize(base.size() * 4);
	// CUSTOM2.x: the joint steps' scale (_joint_offset); .yzw: the heightfield's central-difference normal, for the
	// material's texture projection only. The ENO normals (_normal) take the flatter side at a kink, so on a wall one
	// cell across both its rows get flat normals and the material projected its textures from above down the whole
	// face (long vertical smears); the central difference sees the wall.
	PackedFloat32Array cus2;
	cus2.resize(base.size() * 4);
	// CUSTOM3: the undisplaced point in the chunk's own space, for the material's distance fade of the relief (its
	// vertex stage eases the displaced point back to it, as LEADR filters a displacement: Dupuy et al. 2013).
	PackedFloat32Array cus3;
	cus3.resize(base.size() * 4);
	float *c3 = cus3.ptrw();
	for (uint32_t i = 0; i < base.size(); i++) {
		c3[i * 4 + 0] = float(base[i].x - corner.x);
		c3[i * 4 + 1] = float(base[i].y - corner.y);
		c3[i * 4 + 2] = float(base[i].z - corner.z);
		c3[i * 4 + 3] = 1.0f; // present
	}
	Vector3 *vp = verts.ptrw();
	Vector3 *nw = norms.ptrw();
	float *c0 = cus0.ptrw();
	float *c1 = cus1.ptrw();
	float *c2 = cus2.ptrw();
	const real_t e = 0.3f;
	for (uint32_t i = 0; i < base.size(); i++) {
		if ((i & 255) == 0 && mesh_cancel.load(std::memory_order_relaxed)) {
			return; // dropped (_cancel_meshes): not kept
		}
		const Vector3 p = base[i];
		ReliefFrame frame; // the reads below at p, each once
		real_t rs = 0.0; // the recess's share: the material's analytic relief normal cannot see the recess, so its scales
		// give way there and the recessed face shades by its mesh normals
		vp[i] = _recessed(_cliff_point_framed(p, keep[i], frame), frame.n, keep[i], &rs) - corner;
		_relief_frame_weights((p.x - origin.x) / spacing, (p.z - origin.y) / spacing, frame);
		const Vector3 nb = frame.n;
		const real_t rk = 1.0 - rs;
		const Vector2 w = frame.w * frame.fold;
		{
			const real_t ml = Vector2(nb.x, nb.z).length();
			const real_t tn = ml / MAX(nb.y, real_t(1e-3));
			c0[i * 4 + 0] = p.x;
			c0[i * 4 + 1] = p.y;
			c0[i * 4 + 2] = p.z;
			// _cliff_scale and _bank_scale, their bounds from the frame.
			const real_t kc = cliff_relief * w.x * keep[i];
			if (ml < 1e-4f || kc <= 0.0) {
				c0[i * 4 + 3] = 0.0f;
			} else {
				if (frame.cliff_limit < 0.0) {
					frame.cliff_limit = _cliff_scale_limit(p, tn);
				}
				c0[i * 4 + 3] = float(MIN(kc, frame.cliff_limit) * rk);
			}
			c1[i * 4 + 0] = nb.x;
			c1[i * 4 + 1] = nb.y;
			c1[i * 4 + 2] = nb.z;
			const real_t kb = bank_relief * w.y * keep[i];
			if (ml < 1e-4f || kb <= 0.0) {
				c1[i * 4 + 3] = 0.0f;
			} else {
				if (frame.bank_limit < 0.0) {
					frame.bank_limit = _bank_scale_limit(p, tn);
				}
				c1[i * 4 + 3] = float(MIN(kb, frame.bank_limit) * rk);
			}
			c2[i * 4 + 0] = ml < 1e-4f ? 0.0f : float(cliff_relief * w.x * keep[i] * rk);
			const Vector3 np = _normal_central_at((p.x - origin.x) / spacing, (p.z - origin.y) / spacing);
			c2[i * 4 + 1] = np.x;
			c2[i * 4 + 2] = np.y;
			c2[i * 4 + 3] = np.z;
		}
		if ((w.x <= 0.0 && w.y <= 0.0) || keep[i] <= 0.0) { // the weights reach past 40 degrees now (_relief_weights_at)
			nw[i] = nb;
			continue;
		}
		Vector3 t1 = nb.cross(Vector3(0, 1, 0));
		t1 = t1.length_squared() > 1e-8f ? t1.normalized() : Vector3(1, 0, 0);
		const Vector3 t2 = t1.cross(nb);
		const Vector3 du = _recessed(_cliff_point(p + t1 * e, keep[i]), nb, keep[i]) - _recessed(_cliff_point(p - t1 * e, keep[i]), nb, keep[i]);
		const Vector3 dv = _recessed(_cliff_point(p + t2 * e, keep[i]), nb, keep[i]) - _recessed(_cliff_point(p - t2 * e, keep[i]), nb, keep[i]);
		Vector3 nn = dv.cross(du);
		if (nn.dot(nb) < 0.0) {
			nn = -nn;
		}
		nw[i] = nn.length_squared() > 1e-12f ? nn.normalized() : nb;
	}
	// Folds left over. The scale k (_cliff_scale) eases the relief where its offset changes fast, but it changes fast
	// itself where a bed's step comes into its reach, and k o then falls by more than the distance across the face in
	// a few centimetres: the displaced triangle turns over in plan (the surface folds through itself, black dashes
	// along a cliff's foot). Such a triangle's free vertices are moved until none turns over (the relief is
	// horizontal, so a triangle folds exactly when its plan projection changes orientation). The chunk's sides are
	// left alone, so neighbours still agree on them.
	{
		const real_t x0 = corner.x, x1 = corner.x + n * spacing, z0 = corner.z, z1 = corner.z + n * spacing;
		const real_t eb = spacing * 1e-3f;
		auto on_side = [&](const Vector3 &q) {
			return Math::abs(q.x - x0) < eb || Math::abs(q.x - x1) < eb || Math::abs(q.z - z0) < eb || Math::abs(q.z - z1) < eb;
		};
		// First relaxed: each turned triangle's free vertices take their neighbours' mean displacement (Laplacian
		// smoothing of the offset, as displacement-mapping pipelines repair foldovers), which spreads a too-steep
		// fall over the cells around it. Drawn back toward the heightfield instead, as a last resort, they left a pit
		// in the relief up to its full depth across, whose walls caught the sun's shadow: small dark nicks on lit faces.
		LocalVector<uint8_t> moved;
		moved.resize(base.size());
		memset(moved.ptr(), 0, moved.size());
		LocalVector<uint8_t> mark;
		mark.resize(base.size());
		LocalVector<Vector3> sum_d;
		LocalVector<Vector4> sum_c;
		LocalVector<real_t> cnt;
		const int RELAX = 12;
		for (int it = 0; it < RELAX + 8; it++) {
			if (mesh_cancel.load(std::memory_order_relaxed)) {
				return;
			}
			memset(mark.ptr(), 0, mark.size());
			bool any = false;
			for (uint32_t t = 0; t + 2 < tris.size(); t += 3) {
				const int a = tris[t], b = tris[t + 1], c = tris[t + 2];
				const Vector3 &ba = base[a], &bb = base[b], &bc = base[c];
				const real_t area0 = (bb.x - ba.x) * (bc.z - ba.z) - (bb.z - ba.z) * (bc.x - ba.x);
				if (Math::abs(area0) < 1e-6f * spacing * spacing) {
					continue;
				}
				const Vector3 pa = vp[a] + corner, pb = vp[b] + corner, pc = vp[c] + corner;
				const real_t area1 = (pb.x - pa.x) * (pc.z - pa.z) - (pb.z - pa.z) * (pc.x - pa.x);
				if (area1 / area0 < 0.05f) {
					for (int v : { a, b, c }) {
						if (keep[v] > 0.0 && !on_side(base[v])) {
							mark[v] = 1;
							any = true;
						}
					}
				}
			}
			if (!any) {
				break;
			}
			if (it < RELAX) {
				if (sum_d.is_empty()) {
					sum_d.resize(base.size());
					sum_c.resize(base.size());
					cnt.resize(base.size());
				}
				for (uint32_t i = 0; i < base.size(); i++) {
					if (mark[i]) {
						sum_d[i] = Vector3();
						sum_c[i] = Vector4();
						cnt[i] = 0.0;
					}
				}
				for (uint32_t t = 0; t + 2 < tris.size(); t += 3) {
					for (int e = 0; e < 3; e++) {
						const int v = tris[t + e];
						if (!mark[v]) {
							continue;
						}
						for (int f = 1; f < 3; f++) {
							const int u = tris[t + (e + f) % 3];
							sum_d[v] += vp[u] - (base[u] - corner);
							sum_c[v] += Vector4(c0[u * 4 + 3], c1[u * 4 + 3], c2[u * 4], 0.0f);
							cnt[v] += 1.0;
						}
					}
				}
				for (uint32_t i = 0; i < base.size(); i++) {
					if (mark[i] && cnt[i] > 0.0) {
						vp[i] = (base[i] - corner) + sum_d[i] / cnt[i];
						const Vector4 cc = sum_c[i] / cnt[i];
						c0[i * 4 + 3] = cc.x;
						c1[i * 4 + 3] = cc.y;
						c2[i * 4] = cc.z;
						moved[i] = 1;
					}
				}
			} else {
				for (uint32_t i = 0; i < base.size(); i++) {
					if (mark[i]) {
						vp[i] = (base[i] - corner) + (vp[i] - (base[i] - corner)) * 0.6f;
						c0[i * 4 + 3] *= 0.6f;
						c1[i * 4 + 3] *= 0.6f;
						c2[i * 4] *= 0.6f;
						moved[i] = 1;
					}
				}
			}
		}
		// The moved vertices' normals from the triangles round them as they now stand (area weighted).
		bool any_moved = false;
		for (uint32_t i = 0; i < base.size() && !any_moved; i++) {
			any_moved = moved[i];
		}
		if (any_moved) {
			LocalVector<Vector3> acc;
			acc.resize(base.size());
			for (uint32_t t = 0; t + 2 < tris.size(); t += 3) {
				const int a = tris[t], b = tris[t + 1], c = tris[t + 2];
				if (!moved[a] && !moved[b] && !moved[c]) {
					continue;
				}
				Vector3 fn = (vp[b] - vp[a]).cross(vp[c] - vp[a]);
				const Vector3 nb = _normal_at((base[a].x - origin.x) / spacing, (base[a].z - origin.y) / spacing);
				if (fn.dot(nb) < 0.0) {
					fn = -fn;
				}
				for (int v : { a, b, c }) {
					if (moved[v]) {
						acc[v] += fn;
					}
				}
			}
			for (uint32_t i = 0; i < base.size(); i++) {
				if (moved[i] && acc[i].length_squared() > 1e-12f) {
					nw[i] = acc[i].normalized();
				}
			}
		}
	}
	real_t off = 0.0;
	for (uint32_t i = 0; i < base.size(); i++) {
		off = MAX(off, (vp[i] + corner).distance_squared_to(base[i]));
	}
	// With distance the relief eases back to the undisplaced point, and under the patch it steps back into the face.
	r_job.reach += float(Math::sqrt(off)) + 1.5f * float(cliff_relief + bank_relief);
	PackedInt32Array ia;
	ia.resize(tris.size());
	memcpy(ia.ptrw(), tris.ptr(), tris.size() * sizeof(int));
	Array arrays;
	arrays.resize(RSE::ARRAY_MAX);
	arrays[RSE::ARRAY_VERTEX] = verts;
	arrays[RSE::ARRAY_NORMAL] = norms;
	arrays[RSE::ARRAY_CUSTOM0] = cus0;
	arrays[RSE::ARRAY_CUSTOM1] = cus1;
	arrays[RSE::ARRAY_CUSTOM2] = cus2;
	arrays[RSE::ARRAY_CUSTOM3] = cus3;
	arrays[RSE::ARRAY_INDEX] = ia;
	const uint64_t cflags = (uint64_t(RSE::ARRAY_CUSTOM_RGBA_FLOAT) << RSE::ARRAY_FORMAT_CUSTOM0_SHIFT) | (uint64_t(RSE::ARRAY_CUSTOM_RGBA_FLOAT) << RSE::ARRAY_FORMAT_CUSTOM1_SHIFT) | (uint64_t(RSE::ARRAY_CUSTOM_RGBA_FLOAT) << RSE::ARRAY_FORMAT_CUSTOM2_SHIFT) | (uint64_t(RSE::ARRAY_CUSTOM_RGBA_FLOAT) << RSE::ARRAY_FORMAT_CUSTOM3_SHIFT);
	RS::get_singleton()->mesh_create_surface_data_from_arrays(&r_job.surface, RSE::PRIMITIVE_TRIANGLES, arrays, Array(), Dictionary(), cflags);
	r_job.triangles = int(tris.size() / 3);
}

void Landscape3D::_build_surface(MeshJob &r_job) const {
	if (r_job.mask & 16) {
		_build_cliff_surface(r_job);
		return;
	}
	if (r_job.mask & MASK_LINES) {
		_build_breakline_surface(r_job);
		return;
	}
	const int cx = r_job.chunk % cw;
	const int cz = r_job.chunk / cw;
	const int s = 1 << r_job.level;
	const int n = chunk_quads >> r_job.level;
	PackedVector3Array verts;
	PackedVector3Array norms;
	verts.resize((n + 1) * (n + 1));
	norms.resize((n + 1) * (n + 1));
	Vector3 *vw = verts.ptrw();
	Vector3 *nw = norms.ptrw();
	for (int j = 0; j <= n; j++) {
		for (int i = 0; i <= n; i++) {
			const int x = cx * chunk_quads + i * s;
			const int z = cz * chunk_quads + j * s;
			vw[j * (n + 1) + i] = Vector3((MIN(x, this->vw - 1) - cx * chunk_quads) * spacing, _h(x, z), (MIN(z, vh - 1) - cz * chunk_quads) * spacing); // folded onto the edge past the source
			nw[j * (n + 1) + i] = _normal(x, z);
		}
	}
	LocalVector<int> idx;
	_crease_indices(cx, cz, r_job.level, r_job.mask & 15, idx);
	PackedInt32Array ia;
	const LocalVector<uint8_t> *hl = chunk_holes.getptr(r_job.chunk);
	if (hl) {
		// Triangles touching a hole sample are left out (a cave mouth's passage; its rock hides the edge).
		for (uint32_t t = 0; t < idx.size(); t += 3) {
			if (!_hole_tri(hl, r_job.level, idx[t], idx[t + 1], idx[t + 2])) {
				ia.push_back(idx[t]);
				ia.push_back(idx[t + 1]);
				ia.push_back(idx[t + 2]);
			}
		}
	} else {
		ia.resize(idx.size());
		memcpy(ia.ptrw(), idx.ptr(), idx.size() * sizeof(int));
	}
	Array arrays;
	arrays.resize(RSE::ARRAY_MAX);
	arrays[RSE::ARRAY_VERTEX] = verts;
	arrays[RSE::ARRAY_NORMAL] = norms;
	arrays[RSE::ARRAY_INDEX] = ia;
	RS::get_singleton()->mesh_create_surface_data_from_arrays(&r_job.surface, RSE::PRIMITIVE_TRIANGLES, arrays);
	r_job.triangles = int(ia.size() / 3);
}

/* Breaklines (docs/ideas/survey-terrain.md, item 3) */

// The lines cut into segments, and per chunk the segments within a grid step of it. An open line's ends take the
// mean of their top and bottom, so its wall tapers to nothing there and the ground past the end is whole.
void Landscape3D::_build_breaklines() {
	bl_segs.clear();
	chunk_bl.clear();
	bl_line_materials.clear();
	if (breaklines.is_empty() || cw <= 0 || ch <= 0) {
		return;
	}
	if (bl_default_material.is_null()) {
		// Concrete at the albedo of TerrainMaterial3D's concrete slot (sRGB 0.59: aged concrete about 0.25 to 0.40,
		// US EPA Cool Pavements compendium, Table 2; pavers 0.23 in situ, Karam et al. 2024).
		Ref<StandardMaterial3D> m;
		m.instantiate();
		m->set_albedo(Color(0.59, 0.584, 0.567));
		m->set_roughness(0.9);
		bl_default_material = m;
	}
	const real_t size = chunk_quads * spacing;
	for (int li = 0; li < breaklines.size(); li++) {
		const Ref<TerrainBreakline> bl = breaklines[li];
		bl_line_materials.push_back(bl.is_valid() && bl->get_material().is_valid() ? bl->get_material()->get_rid() : bl_default_material->get_rid());
		if (bl.is_null()) {
			continue;
		}
		const PackedVector2Array pts = bl->get_points();
		const PackedFloat32Array top = bl->get_top();
		const PackedFloat32Array bottom = bl->get_bottom();
		const int n = pts.size();
		if (n < 2) {
			continue;
		}
		if (top.size() != n || bottom.size() != n) {
			WARN_PRINT(vformat("Landscape3D: breakline %d has %d points but %d top and %d bottom heights; left out.", li, n, top.size(), bottom.size()));
			continue;
		}
		const bool closed = bl->is_closed() && n >= 3;
		// The line's points with their heights; an open line gets a point a grid step in from each end (or half its
		// first or last segment, if shorter) carrying the end's heights, and its ends take their mean: the wall
		// tapers to nothing over that last step.
		LocalVector<Vector2> lp;
		LocalVector<float> lt, lb;
		for (int k = 0; k < n; k++) {
			lp.push_back(pts[k]);
			lt.push_back(MAX(top[k], bottom[k]));
			lb.push_back(bottom[k]);
		}
		if (!closed) {
			const real_t in0 = MIN(spacing, 0.5 * lp[0].distance_to(lp[1]));
			const Vector2 p0 = lp[0] + (lp[1] - lp[0]).normalized() * in0;
			const int m = int(lp.size());
			const real_t in1 = MIN(spacing, 0.5 * lp[m - 1].distance_to(lp[m - 2]));
			const Vector2 p1 = lp[m - 1] + (lp[m - 2] - lp[m - 1]).normalized() * in1;
			lp.insert(m - 1, p1);
			lt.insert(m - 1, lt[m - 1]);
			lb.insert(m - 1, lb[m - 1]);
			lp.insert(1, p0);
			lt.insert(1, lt[0]);
			lb.insert(1, lb[0]);
			const int e = int(lp.size()) - 1;
			lt[0] = lb[0] = 0.5f * (lt[0] + lb[0]);
			lt[e] = lb[e] = 0.5f * (lt[e] + lb[e]);
		}
		const int np = int(lp.size());
		const int count = closed ? np : np - 1;
		for (int k = 0; k < count; k++) {
			TerrainBreaklineMesh::Segment s;
			const int k1 = (k + 1) % np;
			s.a = lp[k];
			s.b = lp[k1];
			if (s.a.distance_to(s.b) < 1e-3f) {
				continue;
			}
			s.top_a = lt[k];
			s.bottom_a = lb[k];
			s.top_b = lt[k1];
			s.bottom_b = lb[k1];
			s.line = li;
			const int si = int(bl_segs.size());
			bl_segs.push_back(s);
			const Vector2 lo = Vector2(MIN(s.a.x, s.b.x), MIN(s.a.y, s.b.y)) - origin - Vector2(spacing, spacing);
			const Vector2 hi = Vector2(MAX(s.a.x, s.b.x), MAX(s.a.y, s.b.y)) - origin + Vector2(spacing, spacing);
			const int x0 = CLAMP(int(Math::floor(lo.x / size)), 0, cw - 1), x1 = CLAMP(int(Math::floor(hi.x / size)), 0, cw - 1);
			const int z0 = CLAMP(int(Math::floor(lo.y / size)), 0, ch - 1), z1 = CLAMP(int(Math::floor(hi.y / size)), 0, ch - 1);
			if (hi.x < 0.0 || hi.y < 0.0 || lo.x > cw * size || lo.y > ch * size) {
				continue;
			}
			for (int z = z0; z <= z1; z++) {
				for (int x = x0; x <= x1; x++) {
					// The chunk's square grown by a step, against the segment (Liang-Barsky).
					const Vector2 r0 = origin + Vector2(x * size - spacing, z * size - spacing);
					const Vector2 r1 = r0 + Vector2(size + 2.0 * spacing, size + 2.0 * spacing);
					const Vector2 d = s.b - s.a;
					real_t t0 = 0.0, t1 = 1.0;
					bool in = true;
					const real_t pp[4] = { -d.x, d.x, -d.y, d.y };
					const real_t qq[4] = { s.a.x - r0.x, r1.x - s.a.x, s.a.y - r0.y, r1.y - s.a.y };
					for (int e = 0; e < 4 && in; e++) {
						if (Math::abs(pp[e]) < 1e-12) {
							in = qq[e] >= 0.0;
						} else {
							const real_t r = qq[e] / pp[e];
							if (pp[e] < 0.0) {
								t0 = MAX(t0, r);
							} else {
								t1 = MIN(t1, r);
							}
							in = t0 <= t1;
						}
					}
					if (in) {
						chunk_bl[z * cw + x].push_back(si);
					}
				}
			}
		}
	}
}

// Grid points within a step of a line take the line's height on their side (the nearest segment's): a surveyed
// height grid smears a wall over a cell, and this moves the natural ground to the hard edge, as 3dfier's stitching
// moves soft heights to hard ones (Ledoux et al. 2021). Points (p_x0 + i, p_z0 + j), rows p_stride apart.
void Landscape3D::_stamp_breaklines(float *r_h, int p_stride, int p_x0, int p_z0, int p_w, int p_h) const {
	if (bl_segs.is_empty()) {
		return;
	}
	LocalVector<float> best, best_off;
	for (const TerrainBreaklineMesh::Segment &s : bl_segs) {
		const Vector2 lo = (Vector2(MIN(s.a.x, s.b.x), MIN(s.a.y, s.b.y)) - origin) / spacing - Vector2(1, 1);
		const Vector2 hi = (Vector2(MAX(s.a.x, s.b.x), MAX(s.a.y, s.b.y)) - origin) / spacing + Vector2(1, 1);
		const int i0 = MAX(int(Math::ceil(lo.x)) - p_x0, 0), i1 = MIN(int(Math::floor(hi.x)) - p_x0, p_w - 1);
		const int j0 = MAX(int(Math::ceil(lo.y)) - p_z0, 0), j1 = MIN(int(Math::floor(hi.y)) - p_z0, p_h - 1);
		if (i0 > i1 || j0 > j1) {
			continue;
		}
		if (best.is_empty()) {
			best.resize(size_t(p_w) * p_h);
			best_off.resize(size_t(p_w) * p_h);
			for (float &b : best) {
				b = 1e30f;
			}
		}
		for (int j = j0; j <= j1; j++) {
			for (int i = i0; i <= i1; i++) {
				const Vector2 p = origin + Vector2(p_x0 + i, p_z0 + j) * spacing;
				float t;
				const float d = TerrainBreaklineMesh::distance(s, p, t);
				float &b = best[size_t(j) * p_w + i];
				float &bo = best_off[size_t(j) * p_w + i];
				const float side = s.side(p);
				const float off = Math::abs(side) / MAX(float(s.a.distance_to(s.b)), 1e-6f);
				// Beside a bend both segments are equally near: the one the point stands more squarely off has the
				// right side (TerrainBreaklineMesh::nearest).
				if (d >= float(spacing) || d > b + 1e-4f || (d >= b - 1e-4f && off <= bo)) {
					continue;
				}
				b = d;
				bo = off;
				r_h[size_t(j) * p_stride + i] = side >= 0.0f ? s.top(t) : s.bottom(t);
			}
		}
	}
}

// Cuts the chunk's triangles p_idx (vertex rows of chunk_quads >> p_level + 1, at p_verts, chunk-local) along its
// breaklines: each crossed triangle becomes convex pieces whose sides follow the lines (hard breaklines: constrained
// edges whose heights come from the line, ArcGIS terrain datasets; Kidner et al. 2000), each piece taking the line's
// top or bottom on its side. A point on a side whose neighbour draws no lines (p_mask & MASK_LINES_SIDE << side)
// takes the neighbour's edge height on both sides, so the wall closes there and the seam is whole. The walls between
// the cut points go to r_wall_* (triangles, with their line per triangle), when given.
void Landscape3D::_breakline_triangles(int p_chunk, int p_level, int p_mask, const LocalVector<int> &p_idx, const Vector3 *p_verts, const Vector3 *p_norms, LocalVector<Vector3> &r_verts, LocalVector<Vector3> &r_norms, LocalVector<int> &r_idx, LocalVector<Vector3> *r_wall_verts, LocalVector<Vector3> *r_wall_norms, LocalVector<Vector2> *r_wall_uvs, LocalVector<int> *r_wall_lines) const {
	using namespace TerrainBreaklineMesh;
	const int cx = p_chunk % cw, cz = p_chunk / cw;
	const int s = 1 << p_level;
	const int n = chunk_quads >> p_level;
	const int row = n + 1;
	const real_t step = s * spacing;
	const real_t span = n * step;
	const Vector2 corner = origin + Vector2(cx * chunk_quads, cz * chunk_quads) * spacing;
	r_idx.clear();
	const LocalVector<int> *ids = chunk_bl.getptr(p_chunk);
	if (!ids) {
		r_idx = p_idx;
		return;
	}
	LocalVector<Segment> ls;
	for (int id : *ids) {
		Segment g = bl_segs[id];
		g.a -= corner;
		g.b -= corner;
		ls.push_back(g);
	}
	// The edge height of a side drawn without lines (the neighbour's plain edge: its own step, doubled when coarser).
	auto taper = [&](const Vector2 &p, float &r_hh) -> bool {
		for (int sd = 0; sd < 4; sd++) {
			if (!(p_mask & (MASK_LINES_SIDE << sd))) {
				continue;
			}
			const real_t e = spacing * 1e-3;
			const bool on = (sd == 0 && Math::abs(p.y) < e) || (sd == 1 && Math::abs(p.x - span) < e) || (sd == 2 && Math::abs(p.y - span) < e) || (sd == 3 && Math::abs(p.x) < e);
			if (!on) {
				continue;
			}
			const int es = s * ((p_mask & (1 << sd)) ? 2 : 1);
			const real_t u = (sd == 0 || sd == 2) ? p.x : p.y;
			const int k = CLAMP(int(Math::floor(u / (es * spacing))), 0, MAX(0, chunk_quads / es - 1));
			const float f = float(CLAMP(u / (es * spacing) - k, real_t(0.0), real_t(1.0)));
			const int fixed = (sd == 0 || sd == 3) ? 0 : chunk_quads;
			int ax, az, bx, bz;
			if (sd == 0 || sd == 2) {
				ax = cx * chunk_quads + k * es;
				bx = ax + es;
				az = bz = cz * chunk_quads + fixed;
			} else {
				az = cz * chunk_quads + k * es;
				bz = az + es;
				ax = bx = cx * chunk_quads + fixed;
			}
			r_hh = Math::lerp(_h(ax, az), _h(bx, bz), f);
			return true;
		}
		return false;
	};
	struct WallPoint {
		int seg;
		float t;
		Vector2 p;
		float top, bottom;
	};
	LocalVector<WallPoint> wall_points;
	r_verts.resize(row * row);
	memcpy(r_verts.ptr(), p_verts, sizeof(Vector3) * row * row);
	if (p_norms) {
		r_norms.resize(row * row);
		memcpy(r_norms.ptr(), p_norms, sizeof(Vector3) * row * row);
	}
	LocalVector<int> cand;
	LocalVector<Piece> pieces;
	LocalVector<int> pv;
	for (uint32_t t = 0; t + 2 < p_idx.size(); t += 3) {
		const int va = p_idx[t], vb = p_idx[t + 1], vc = p_idx[t + 2];
		const Vector2 pa(p_verts[va].x, p_verts[va].z), pb(p_verts[vb].x, p_verts[vb].z), pc(p_verts[vc].x, p_verts[vc].z);
		cand.clear();
		for (uint32_t k = 0; k < ls.size(); k++) {
			if (touches(ls[k], pa, pb, pc)) {
				cand.push_back(int(k));
			}
		}
		if (cand.is_empty()) {
			r_idx.push_back(va);
			r_idx.push_back(vb);
			r_idx.push_back(vc);
			continue;
		}
		Piece tri;
		const int vs[3] = { va, vb, vc };
		for (int k = 0; k < 3; k++) {
			Vertex v;
			v.p = Vector2(p_verts[vs[k]].x, p_verts[vs[k]].z);
			v.grid = vs[k];
			tri.push_back(v);
		}
		pieces.clear();
		cut(tri, ls.ptr(), cand.ptr(), int(cand.size()), pieces);
		const real_t area = (pb - pa).cross(pc - pa);
		for (Piece &pc_ : pieces) {
			snap(pc_, ls.ptr(), cand.ptr(), int(cand.size()));
			const Vector2 mid = centre(pc_);
			pv.clear();
			for (const Vertex &v : pc_) {
				if (v.seg < 0) {
					pv.push_back(v.grid);
					continue;
				}
				const Segment &g = ls[v.seg];
				float edge_h = 0.0f;
				const bool closed_here = taper(v.p, edge_h);
				// The piece's side of this vertex's own line (another line may bound the piece too).
				float nd, nt;
				const int ns = nearest(ls.ptr(), int(ls.size()), mid, g.line, nd, nt);
				const bool top = ns >= 0 && ls[ns].side(mid) > 0.0f;
				const float hh = closed_here ? edge_h : (top ? g.top(v.t) : g.bottom(v.t));
				pv.push_back(int(r_verts.size()));
				r_verts.push_back(Vector3(v.p.x, hh, v.p.y));
				if (p_norms) {
					// The triangle's normals, barycentric at the point.
					const real_t wa = (pb - v.p).cross(pc - v.p) / area, wb = (pc - v.p).cross(pa - v.p) / area;
					const real_t wc = 1.0 - wa - wb;
					r_norms.push_back((p_norms[va] * wa + p_norms[vb] * wb + p_norms[vc] * wc).normalized());
				}
				// A wall point on every segment through here: at a bend both walls start from it.
				for (int id : cand) {
					float st;
					if (id == v.seg) {
						st = v.t;
					} else if (distance(ls[id], v.p, st) > spacing * 1e-3) {
						continue;
					}
					wall_points.push_back({ id, st, v.p, closed_here ? edge_h : ls[id].top(st), closed_here ? edge_h : ls[id].bottom(st) });
				}
			}
			// Fanned from the vertex that leaves the fewest triangles without area: a vertex on a straight side must be
			// a corner of one, or the piece beside it, which has it, stands off this one there.
			const uint32_t np = pv.size();
			auto flat = [&](uint32_t p_from, uint32_t p_k) {
				const Vector3 &a = r_verts[pv[p_from]], &b = r_verts[pv[(p_from + p_k) % np]], &c = r_verts[pv[(p_from + p_k + 1) % np]];
				return Math::abs(Vector2(b.x - a.x, b.z - a.z).cross(Vector2(c.x - a.x, c.z - a.z))) < 1e-9;
			};
			uint32_t from = 0, fewest = UINT32_MAX;
			for (uint32_t f = 0; f < np && fewest > 0; f++) {
				uint32_t n_flat = 0;
				for (uint32_t k = 1; k + 1 < np; k++) {
					n_flat += flat(f, k) ? 1 : 0;
				}
				if (n_flat < fewest) {
					fewest = n_flat;
					from = f;
				}
			}
			for (uint32_t k = 1; k + 1 < np; k++) {
				if (flat(from, k)) {
					continue;
				}
				r_idx.push_back(pv[from]);
				r_idx.push_back(pv[(from + k) % np]);
				r_idx.push_back(pv[(from + k + 1) % np]);
			}
		}
	}
	if (!r_wall_verts || wall_points.is_empty()) {
		return;
	}
	struct ByLine {
		_FORCE_INLINE_ bool operator()(const WallPoint &a, const WallPoint &b) const { return a.seg != b.seg ? a.seg < b.seg : a.t < b.t; }
	};
	wall_points.sort_custom<ByLine>();
	for (uint32_t i = 0; i + 1 < wall_points.size(); i++) {
		const WallPoint &q0 = wall_points[i];
		const WallPoint &q1 = wall_points[i + 1];
		if (q0.seg != q1.seg || q1.t - q0.t < 1e-6f) {
			continue;
		}
		if (q0.top - q0.bottom < 1e-4f && q1.top - q1.bottom < 1e-4f) {
			continue; // closed here (an open end, a side drawn without lines)
		}
		const Segment &g = ls[q0.seg];
		const Vector2 d = (g.b - g.a).normalized();
		const Vector3 nn(d.y, 0.0, -d.x); // facing the bottom side
		const float len = (g.b - g.a).length();
		const Vector3 t0(q0.p.x, q0.top, q0.p.y), t1(q1.p.x, q1.top, q1.p.y), b0(q0.p.x, q0.bottom, q0.p.y), b1(q1.p.x, q1.bottom, q1.p.y);
		// Clockwise seen from the bottom side (the front faces here).
		const Vector3 tri[6] = { t0, b1, t1, t0, b0, b1 };
		const Vector2 uv[6] = { Vector2(q0.t * len, 0.0), Vector2(q1.t * len, q1.top - q1.bottom), Vector2(q1.t * len, 0.0), Vector2(q0.t * len, 0.0), Vector2(q0.t * len, q0.top - q0.bottom), Vector2(q1.t * len, q1.top - q1.bottom) };
		for (int k = 0; k < 6; k += 3) {
			if ((tri[k + 1] - tri[k]).cross(tri[k + 2] - tri[k]).length_squared() < 1e-12) {
				continue;
			}
			for (int j = 0; j < 3; j++) {
				r_wall_verts->push_back(tri[k + j]);
				if (r_wall_norms) {
					r_wall_norms->push_back(nn);
				}
				if (r_wall_uvs) {
					r_wall_uvs->push_back(uv[k + j]);
				}
			}
			if (r_wall_lines) {
				r_wall_lines->push_back(g.line);
			}
		}
	}
}

// A chunk drawn with its breaklines: the grid as _build_surface makes it, its triangles cut along the lines, and the
// walls as surfaces of their own, one per material.
void Landscape3D::_build_breakline_surface(MeshJob &r_job) const {
	const int cx = r_job.chunk % cw;
	const int cz = r_job.chunk / cw;
	const int s = 1 << r_job.level;
	const int n = chunk_quads >> r_job.level;
	const int row = n + 1;
	LocalVector<Vector3> gv, gn;
	gv.resize(row * row);
	gn.resize(row * row);
	for (int j = 0; j <= n; j++) {
		for (int i = 0; i <= n; i++) {
			const int x = cx * chunk_quads + i * s;
			const int z = cz * chunk_quads + j * s;
			gv[j * row + i] = Vector3((MIN(x, this->vw - 1) - cx * chunk_quads) * spacing, _h(x, z), (MIN(z, vh - 1) - cz * chunk_quads) * spacing);
			gn[j * row + i] = _normal(x, z);
		}
	}
	LocalVector<int> idx, kept;
	_crease_indices(cx, cz, r_job.level, r_job.mask & 15, idx);
	if (const LocalVector<uint8_t> *hl = chunk_holes.getptr(r_job.chunk)) {
		for (uint32_t t = 0; t < idx.size(); t += 3) {
			if (!_hole_tri(hl, r_job.level, idx[t], idx[t + 1], idx[t + 2])) {
				kept.push_back(idx[t]);
				kept.push_back(idx[t + 1]);
				kept.push_back(idx[t + 2]);
			}
		}
	} else {
		kept = idx;
	}
	LocalVector<Vector3> verts, norms, wv, wn;
	LocalVector<Vector2> wuv;
	LocalVector<int> ia, wl;
	_breakline_triangles(r_job.chunk, r_job.level, r_job.mask, kept, gv.ptr(), gn.ptr(), verts, norms, ia, &wv, &wn, &wuv, &wl);
	PackedVector3Array pv, pn;
	pv.resize(verts.size());
	pn.resize(norms.size());
	memcpy(pv.ptrw(), verts.ptr(), verts.size() * sizeof(Vector3));
	memcpy(pn.ptrw(), norms.ptr(), norms.size() * sizeof(Vector3));
	PackedInt32Array pi;
	pi.resize(ia.size());
	memcpy(pi.ptrw(), ia.ptr(), ia.size() * sizeof(int));
	Array arrays;
	arrays.resize(RSE::ARRAY_MAX);
	arrays[RSE::ARRAY_VERTEX] = pv;
	arrays[RSE::ARRAY_NORMAL] = pn;
	arrays[RSE::ARRAY_INDEX] = pi;
	RS::get_singleton()->mesh_create_surface_data_from_arrays(&r_job.surface, RSE::PRIMITIVE_TRIANGLES, arrays);
	r_job.triangles = int(ia.size() / 3);
	// Walls, grouped by material.
	r_job.walls.clear();
	r_job.wall_materials.clear();
	LocalVector<RID> mats;
	for (int l : wl) {
		const RID m = l < int(bl_line_materials.size()) ? bl_line_materials[l] : RID();
		if (mats.find(m) < 0) {
			mats.push_back(m);
		}
	}
	for (const RID &m : mats) {
		PackedVector3Array v, nn;
		PackedVector2Array uv;
		for (uint32_t t = 0; t < wl.size(); t++) {
			const RID tm = wl[t] < int(bl_line_materials.size()) ? bl_line_materials[wl[t]] : RID();
			if (tm != m) {
				continue;
			}
			for (int k = 0; k < 3; k++) {
				v.push_back(wv[t * 3 + k]);
				nn.push_back(wn[t * 3 + k]);
				uv.push_back(wuv[t * 3 + k]);
			}
		}
		Array wa;
		wa.resize(RSE::ARRAY_MAX);
		wa[RSE::ARRAY_VERTEX] = v;
		wa[RSE::ARRAY_NORMAL] = nn;
		wa[RSE::ARRAY_TEX_UV] = uv;
		RenderingServerTypes::SurfaceData sd;
		RS::get_singleton()->mesh_create_surface_data_from_arrays(&sd, RSE::PRIMITIVE_TRIANGLES, wa);
		r_job.walls.push_back(sd);
		r_job.wall_materials.push_back(m);
		r_job.triangles += v.size() / 3;
	}
}

// The height under a point (grid units from the origin) where a breakline crosses its cell: the cut piece of the
// level 0 triangle that holds it. False away from any line.
bool Landscape3D::_breakline_height(real_t p_fx, real_t p_fz, real_t &r_h) const {
	if (bl_segs.is_empty() || p_fx < 0.0 || p_fz < 0.0 || p_fx >= gw - 1 || p_fz >= gh - 1) {
		return false;
	}
	const int x = int(Math::floor(p_fx)), z = int(Math::floor(p_fz));
	const int cxi = MIN(x / chunk_quads, cw - 1), czi = MIN(z / chunk_quads, ch - 1);
	const int chunk = czi * cw + cxi;
	const LocalVector<int> *ids = chunk_bl.getptr(chunk);
	if (!ids) {
		return false;
	}
	// The cell's two triangles as the level 0 mesh cuts it (the diagonal whose ends differ least, _crease_indices_at).
	const int lx = x - cxi * chunk_quads, lz = z - czi * chunk_quads;
	const int row = chunk_quads + 1;
	const float h00 = _h(x, z), h10 = _h(x + 1, z), h01 = _h(x, z + 1), h11 = _h(x + 1, z + 1);
	LocalVector<Vector3> gv;
	gv.resize(row * row);
	const int v00 = lz * row + lx, v10 = v00 + 1, v01 = v00 + row, v11 = v01 + 1;
	gv[v00] = Vector3(lx * spacing, h00, lz * spacing);
	gv[v10] = Vector3((lx + 1) * spacing, h10, lz * spacing);
	gv[v01] = Vector3(lx * spacing, h01, (lz + 1) * spacing);
	gv[v11] = Vector3((lx + 1) * spacing, h11, (lz + 1) * spacing);
	LocalVector<int> idx;
	if (Math::abs(h00 - h11) <= Math::abs(h10 - h01)) {
		idx = LocalVector<int>({ v00, v10, v11, v01, v00, v11 });
	} else {
		idx = LocalVector<int>({ v00, v10, v01, v10, v11, v01 });
	}
	LocalVector<Vector3> verts, norms;
	LocalVector<int> ia;
	_breakline_triangles(chunk, 0, 0, idx, gv.ptr(), nullptr, verts, norms, ia, nullptr, nullptr, nullptr, nullptr);
	const Vector2 p((p_fx - cxi * chunk_quads) * spacing, (p_fz - czi * chunk_quads) * spacing);
	for (uint32_t t = 0; t + 2 < ia.size(); t += 3) {
		const Vector3 &a = verts[ia[t]], &b = verts[ia[t + 1]], &c = verts[ia[t + 2]];
		const Vector2 a2(a.x, a.z), b2(b.x, b.z), c2(c.x, c.z);
		const real_t area = (b2 - a2).cross(c2 - a2);
		if (Math::abs(area) < 1e-12) {
			continue;
		}
		const real_t wa = (b2 - p).cross(c2 - p) / area, wb = (c2 - p).cross(a2 - p) / area, wc = 1.0 - wa - wb;
		const real_t e = -1e-5;
		if (wa >= e && wb >= e && wc >= e) {
			r_h = a.y * wa + b.y * wb + c.y * wc;
			return true;
		}
	}
	return false;
}

// How far the material moves the mesh's vertices, so the GPU culls its clusters by their own bounds (Unreal's Max World Position Offset
// Displacement grows Nanite's clusters the same way). Unknown, each cluster grew by a third of the mesh: 85 m for a tile 256 m wide.
void Landscape3D::_declare_motion(RID p_mesh, const MeshJob &p_job) {
	RS::get_singleton()->mesh_set_custom_aabb(p_mesh, p_job.surface.aabb.grow(p_job.reach));
	RS::get_singleton()->mesh_set_motion_bounds(p_mesh, AABB(), 0.0f, p_job.reach, Vector2());
}

void Landscape3D::_add_mesh_entry(MeshEntry &r_entry, MeshJob &r_job) {
	RS *rs = RS::get_singleton();
	r_entry.mesh = rs->mesh_create();
	// The heights are in the mesh: its material only eases the relief in and out, so the cluster LOD's errors hold.
	rs->mesh_set_cluster_lod(r_entry.mesh, true);
	_declare_motion(r_entry.mesh, r_job);
	rs->mesh_add_surface(r_entry.mesh, r_job.surface);
	if (!r_job.walls.is_empty()) {
		r_entry.wall = rs->mesh_create();
		rs->mesh_set_cluster_lod(r_entry.wall, true);
		for (uint32_t i = 0; i < r_job.walls.size(); i++) {
			rs->mesh_add_surface(r_entry.wall, r_job.walls[i]);
			rs->mesh_surface_set_material(r_entry.wall, int(i), r_job.wall_materials[i]);
		}
	}
	r_entry.triangles = r_job.triangles;
}

void Landscape3D::_free_wall(Chunk &r_chunk) {
	if (r_chunk.wall_instance.is_valid()) {
		RS::get_singleton()->free_rid(r_chunk.wall_instance);
		r_chunk.wall_instance = RID();
	}
}

// The chunk's walls follow its drawn mesh: shown with it, gone with it.
void Landscape3D::_sync_wall(int p_chunk) {
	Chunk &c = chunks[p_chunk];
	RID wall;
	if (c.instance.is_valid() && c.mesh_key != UINT64_MAX) {
		if (const MeshEntry *e = meshes.getptr(c.mesh_key)) {
			wall = e->wall;
		}
	}
	if (!wall.is_valid()) {
		_free_wall(c);
		return;
	}
	RS *rs = RS::get_singleton();
	if (!c.wall_instance.is_valid()) {
		if (!is_inside_tree() || get_world_3d().is_null()) {
			return;
		}
		c.wall_instance = rs->instance_create();
		rs->instance_set_scenario(c.wall_instance, get_world_3d()->get_scenario());
		rs->instance_set_visible(c.wall_instance, is_visible_in_tree());
		rs->instance_geometry_set_cast_shadows_setting(c.wall_instance, cast_shadows ? RSE::SHADOW_CASTING_SETTING_ON : RSE::SHADOW_CASTING_SETTING_OFF);
	}
	const Vector3 corner(origin.x + (p_chunk % cw) * chunk_quads * spacing, 0.0, origin.y + (p_chunk / cw) * chunk_quads * spacing);
	rs->instance_set_transform(c.wall_instance, get_global_transform() * Transform3D(Basis(), corner));
	rs->instance_set_base(c.wall_instance, wall);
}

void Landscape3D::_mesh_task(uint32_t p_index, void *p_userdata) {
	if (mesh_cancel.load(std::memory_order_relaxed)) {
		return; // dropped: the ground under it is changing
	}
	if (mesh_jobs[p_index].tile >= 0) {
		_build_tile_surface(mesh_jobs[p_index]);
	} else {
		_build_surface(mesh_jobs[p_index]);
	}
	if (mesh_cancel.load(std::memory_order_relaxed)) {
		return; // cut short: not kept
	}
	mesh_jobs[p_index].built = true;
}

void Landscape3D::_set_chunk_mesh(int p_chunk, int p_level, int p_mask) {
	Chunk &c = chunks[p_chunk];
	const uint64_t key = _mesh_key(p_chunk, p_level, p_mask);
	if (key == c.mesh_key) {
		_sync_wall(p_chunk);
		return;
	}
	MeshEntry *e = meshes.getptr(key);
	if (!e) {
		// Not built ahead (only when called outside a pick): build it here.
		MeshJob job;
		job.key = key;
		job.chunk = p_chunk;
		job.level = p_level;
		job.mask = p_mask;
		_build_surface(job);
		mesh_builds_late++;
		MeshEntry entry;
		_add_mesh_entry(entry, job);
		meshes.insert(key, entry);
		mesh_builds++;
		e = meshes.getptr(key);
	}
	if (c.mesh_key != UINT64_MAX) {
		MeshEntry *old = meshes.getptr(c.mesh_key);
		if (old) {
			old->users--;
			old->last_used = frame;
		}
		if (c.lod != p_level) {
			lod_switches++;
		}
	}
	e->users++;
	e->last_used = frame;
	if (virtual_texture.is_valid()) {
		// The VT's pages hold the mesh as drawn when they baked. The same heights at another level move the surface
		// by at most the two levels' errors (and the relief, drawn at level 0 only); new heights or a chunk drawn
		// anew, by anything.
		// Heights read again (gen bumped) move it by as much as they moved, on top of that.
		real_t change = 1e9;
		if (c.mesh_key != UINT64_MAX) {
			change = MAX(c.error[MIN(c.lod, 7)], c.error[MIN(p_level, 7)]);
			if (MIN(c.lod, p_level) == 0) {
				change = MAX(change, MAX(cliff_relief, bank_relief));
			}
			if ((c.mesh_key >> 40) != (key >> 40)) {
				change += c.vt_change;
			}
		}
		c.vt_change = 0.0f;
		const real_t size = chunk_quads * spacing;
		const Rect2 r(origin.x + (p_chunk % cw) * size, origin.y + (p_chunk / cw) * size, size, size);
		virtual_texture->invalidate_geometry(r.grow(spacing + MAX(cliff_relief, bank_relief)), change);
	}
	c.mesh_key = key;
	c.lod = p_level;
	c.mask = p_mask;
	if (c.instance.is_valid()) {
		RS::get_singleton()->instance_set_base(c.instance, e->mesh);
	}
	_sync_wall(p_chunk);
}

void Landscape3D::_evict(bool p_all) {
	LocalVector<uint64_t> gone;
	for (KeyValue<uint64_t, MeshEntry> &kv : meshes) {
		if (p_all || (kv.value.users <= 0 && frame - kv.value.last_used > MESH_TTL)) {
			gone.push_back(kv.key);
		}
	}
	for (uint64_t key : gone) {
		RS::get_singleton()->free_rid(meshes[key].mesh);
		if (meshes[key].wall.is_valid()) {
			RS::get_singleton()->free_rid(meshes[key].wall);
		}
		meshes.erase(key);
	}
}

/* Collision */

// What the collision follows: collision_target, else the camera.
Node3D *Landscape3D::_collision_node() const {
	if (!is_inside_tree()) {
		return nullptr;
	}
	if (!collision_target.is_empty()) {
		return Object::cast_to<Node3D>(get_node_or_null(collision_target));
	}
	return _camera();
}

// One static heightfield per chunk within collision_radius of the target, at full detail (level 0, whatever level
// the chunk is drawn at), split like the drawn level 0 mesh. Tiles are freed past 1.25 x the radius. A chunk not read
// in full yet gets its tile once read; the target's own chunk and its neighbours are read at once. Every
// StreamingSource3D driving SYSTEM_TERRAIN_COLLISION gets the same round it (its radius, else collision_radius times
// its range_scale), so a vehicle or a second camera out of view still has ground under it.
void Landscape3D::_update_collision() {
	const bool on = collision_enabled && !chunks.is_empty() && is_inside_tree() && get_world_3d().is_valid() && !Engine::get_singleton()->is_editor_hint();
	Node3D *tn = on ? _collision_node() : nullptr;
	StreamingViews sv;
	if (on) {
		sv.read(StreamingSource3D::SYSTEM_TERRAIN_COLLISION, collision_radius, tn, get_global_transform().affine_inverse());
	}
	if (sv.is_empty()) {
		if (collision_tiles > 0) {
			_free_all_collision();
		}
		return;
	}
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	const real_t size = chunk_quads * spacing;
	auto rect = [&](int p_cx, int p_cz) {
		return Rect2(origin.x + p_cx * size, origin.y + p_cz * size, size, size);
	};
	// Tiles out of every view's reach (1.25 x, so a viewer on the edge does not churn them) go.
	for (uint32_t i = 0; i < chunks.size() && collision_tiles > 0; i++) {
		if (chunks[i].body.is_valid()) {
			const Rect2 r = rect(i % cw, i / cw);
			bool keep = false;
			for (const StreamingView &v : sv.views) {
				if (v.distance_xz(r) <= v.reach * 1.25f) {
					keep = true;
					break;
				}
			}
			if (!keep) {
				_free_collision(int(i));
			}
		}
	}
	// The ground right under each viewer cannot wait for the stream.
	LocalVector<int> urgent;
	for (const StreamingView &v : sv.views) {
		const int tx = int(Math::floor((v.from.x - origin.x) / size));
		const int tz = int(Math::floor((v.from.z - origin.y) / size));
		for (int z = MAX(0, tz - 1); z <= MIN(ch - 1, tz + 1); z++) {
			for (int x = MAX(0, tx - 1); x <= MIN(cw - 1, tx + 1); x++) {
				const int i = z * cw + x;
				if (!chunks[i].fine && v.distance_xz(rect(x, z)) <= v.reach && urgent.find(i) < 0) {
					urgent.push_back(i);
				}
			}
		}
	}
	if (!urgent.is_empty() && _stream_generator()) {
		_finish_meshes(true);
		_finish_heights(true);
		LocalVector<int> left;
		for (int i : urgent) {
			if (!chunks[i].fine) {
				left.push_back(i);
			}
		}
		_read_chunks(left);
	}
	// The drawn relief within collision_relief_radius of the nearest view (it costs about 4,000 relief reads a tile): a
	// tile that comes into that reach, or leaves it by a chunk's width, is built again.
	const bool relief_on = collision_relief && (cliff_relief > 0.0 || bank_relief > 0.0 || terracette_relief > 0.0);
	auto near_view = [&](const Rect2 &p_r) {
		real_t d = 1e30f;
		for (const StreamingView &v : sv.views) {
			d = MIN(d, v.distance_xz(p_r));
		}
		return d;
	};
	for (uint32_t i = 0; i < chunks.size() && collision_tiles > 0; i++) {
		if (chunks[i].body.is_valid()) {
			const real_t d = near_view(rect(i % cw, i / cw));
			const bool want = relief_on && d <= collision_relief_radius;
			if (chunks[i].shape_relief != want && (want || d > collision_relief_radius + size)) {
				_free_collision(int(i));
			}
		}
	}
	// New tiles, by the views' priority then distance (StreamingViews::order_xz).
	LocalVector<Pair<real_t, int>> wanted;
	HashSet<int> seen;
	for (const StreamingView &v : sv.views) {
		const Vector3 lo(MIN(v.from.x, v.to.x) - v.reach, 0, MIN(v.from.z, v.to.z) - v.reach);
		const Vector3 hi(MAX(v.from.x, v.to.x) + v.reach, 0, MAX(v.from.z, v.to.z) + v.reach);
		// One chunk more each way: a chunk whose edge lies exactly at the reach is in.
		const int x0 = MAX(0, int(Math::floor((lo.x - origin.x) / size)) - 1);
		const int x1 = MIN(cw - 1, int(Math::floor((hi.x - origin.x) / size)) + 1);
		const int z0 = MAX(0, int(Math::floor((lo.z - origin.y) / size)) - 1);
		const int z1 = MIN(ch - 1, int(Math::floor((hi.z - origin.y) / size)) + 1);
		for (int z = z0; z <= z1; z++) {
			for (int x = x0; x <= x1; x++) {
				const int i = z * cw + x;
				if (!chunks[i].body.is_valid() && chunks[i].fine && v.distance_xz(rect(x, z)) <= v.reach && !seen.has(i)) {
					seen.insert(i);
					wanted.push_back(Pair<real_t, int>(sv.order_xz(rect(x, z)), i));
				}
			}
		}
	}
	wanted.sort_custom<PairSort<real_t, int>>();
	for (const Pair<real_t, int> &w : wanted) {
		_collision_tile(w.second, relief_on && near_view(rect(w.second % cw, w.second / cw)) <= collision_relief_radius);
	}
	last_collision_usec = double(OS::get_singleton()->get_ticks_usec() - t0);
}

void Landscape3D::_collision_tile(int p_chunk, bool p_relief) {
	PhysicsServer3D *ps = PhysicsServer3D::get_singleton();
	Chunk &c = chunks[p_chunk];
	const int cx = p_chunk % cw, cz = p_chunk / cw;
	const int row = chunk_quads + 1;
	PackedFloat32Array h;
	h.resize(row * row);
	float *w = h.ptrw();
	for (int j = 0; j < row; j++) {
		if (paged) {
			for (int i = 0; i < row; i++) {
				w[j * row + i] = _h(cx * chunk_quads + i, cz * chunk_quads + j);
			}
		} else {
			memcpy(w + j * row, heights.ptr() + size_t(cz * chunk_quads + j) * gw + cx * chunk_quads, row * sizeof(float));
		}
	}
	if (const LocalVector<uint8_t> *hl = chunk_holes.getptr(p_chunk)) {
		// A NaN height is a hole for every physics backend here (PhysX eHOLE, Jolt FLT_MAX, Godot Physics): it takes
		// every triangle touching the sample, so only samples whose quads are all holes go (the collision hole sits
		// inside the drawn one; the cave block's own collision covers its edge).
		const int n = chunk_quads;
		for (int j = 0; j < row; j++) {
			for (int i = 0; i < row; i++) {
				bool all = true;
				for (int k = 0; k < 4 && all; k++) {
					const int qi = i - 1 + (k & 1), qj = j - 1 + (k >> 1);
					all = qi >= 0 && qj >= 0 && qi < n && qj < n && (*hl)[qj * n + qi];
				}
				if (all) {
					w[j * row + i] = Math::NaN;
				}
			}
		}
	}
	// Breaklines: the cells they cross and the ring round them leave the heightfield (a sample goes only when all its
	// cells do) and are a triangle mesh instead, cut along the lines with their walls, as the near mesh draws them.
	PackedVector3Array wall_faces;
	LocalVector<uint8_t> band;
	if (breakline_levels > 0 && chunk_bl.has(p_chunk)) {
		const int n = chunk_quads;
		LocalVector<Vector3> gv;
		gv.resize(row * row);
		for (int j = 0; j < row; j++) {
			for (int i = 0; i < row; i++) {
				gv[j * row + i] = Vector3(i * spacing, w[j * row + i], j * spacing);
			}
		}
		const Vector2 corner = origin + Vector2(cx * chunk_quads, cz * chunk_quads) * spacing;
		LocalVector<uint8_t> crossed;
		crossed.resize(n * n);
		memset(crossed.ptr(), 0, crossed.size());
		for (int id : chunk_bl[p_chunk]) {
			TerrainBreaklineMesh::Segment g = bl_segs[id];
			g.a -= corner;
			g.b -= corner;
			const int i0 = MAX(int(Math::floor(MIN(g.a.x, g.b.x) / spacing)) - 1, 0), i1 = MIN(int(Math::floor(MAX(g.a.x, g.b.x) / spacing)) + 1, n - 1);
			const int j0 = MAX(int(Math::floor(MIN(g.a.y, g.b.y) / spacing)) - 1, 0), j1 = MIN(int(Math::floor(MAX(g.a.y, g.b.y) / spacing)) + 1, n - 1);
			for (int j = j0; j <= j1; j++) {
				for (int i = i0; i <= i1; i++) {
					const Vector2 q00(i * spacing, j * spacing), q11((i + 1) * spacing, (j + 1) * spacing);
					const Vector2 q10(q11.x, q00.y), q01(q00.x, q11.y);
					if (TerrainBreaklineMesh::touches(g, q00, q10, q11) || TerrainBreaklineMesh::touches(g, q00, q11, q01)) {
						crossed[j * n + i] = 1;
					}
				}
			}
		}
		band.resize(n * n);
		memset(band.ptr(), 0, band.size());
		for (int j = 0; j < n; j++) {
			for (int i = 0; i < n; i++) {
				if (!crossed[j * n + i]) {
					continue;
				}
				for (int dj = -1; dj <= 1; dj++) {
					for (int di = -1; di <= 1; di++) {
						const int qi = i + di, qj = j + dj;
						if (qi >= 0 && qj >= 0 && qi < n && qj < n) {
							band[qj * n + qi] = 1;
						}
					}
				}
			}
		}
		LocalVector<int> idx, kept;
		_crease_indices(cx, cz, 0, 0, idx);
		const LocalVector<uint8_t> *hl = chunk_holes.getptr(p_chunk);
		for (uint32_t t = 0; t < idx.size(); t += 3) {
			const int qi = MIN(MIN(idx[t] % row, idx[t + 1] % row), idx[t + 2] % row);
			const int qj = MIN(MIN(idx[t] / row, idx[t + 1] / row), idx[t + 2] / row);
			if (qi < n && qj < n && band[qj * n + qi] && !(hl && _hole_tri(hl, 0, idx[t], idx[t + 1], idx[t + 2]))) {
				kept.push_back(idx[t]);
				kept.push_back(idx[t + 1]);
				kept.push_back(idx[t + 2]);
			}
		}
		LocalVector<Vector3> verts, norms, wv;
		LocalVector<int> ia;
		_breakline_triangles(p_chunk, 0, 0, kept, gv.ptr(), nullptr, verts, norms, ia, &wv, nullptr, nullptr, nullptr);
		wall_faces.resize(ia.size() + wv.size());
		Vector3 *fw = wall_faces.ptrw();
		for (uint32_t k = 0; k < ia.size(); k++) {
			fw[k] = verts[ia[k]];
		}
		for (uint32_t k = 0; k < wv.size(); k++) {
			fw[ia.size() + k] = wv[k];
		}
		for (int j = 0; j < row; j++) {
			for (int i = 0; i < row; i++) {
				bool all = true;
				for (int k = 0; k < 4 && all; k++) {
					const int qi = i - 1 + (k & 1), qj = j - 1 + (k >> 1);
					all = qi >= 0 && qj >= 0 && qi < n && qj < n && band[qj * n + qi];
				}
				if (all) {
					w[j * row + i] = Math::NaN;
				}
			}
		}
	}
	float lo = c.min_h, hi = c.max_h;
	c.shape_relief = p_relief;
	if (p_relief) {
		// The relief the vertex shader adds (cliff ledges, bank slumps, terracette steps: WorldGround.relief_at) in the
		// collision too, at each sample: without it a foot on steep grass floated or sank by the step's height (up to
		// about half a metre on 30 to 45 degree slopes, terrain_gen --walk-gap). The vertical share of the drawn push,
		// as the contract gives it; the cliff kit's recess is the kit's own collision. Rows in parallel (about 18 ms a
		// 64-quad tile on one core).
		RWLockRead hl(heights_lock);
		LocalVector<float> rlo, rhi;
		rlo.resize(row);
		rhi.resize(row);
		TerrainClimate::parallel_for(row, [&](int j) {
			float l = 1e30f, u = -1e30f;
			for (int i = 0; i < row; i++) {
				float &v = w[j * row + i];
				if (Math::is_nan(v)) {
					continue;
				}
				if (!band.is_empty()) {
					// Next to the breaklines' mesh (which has no relief, as their near chunks draw none): none here.
					bool by = false;
					const int n = chunk_quads;
					for (int k = 0; k < 4 && !by; k++) {
						const int qi = i - 1 + (k & 1), qj = j - 1 + (k >> 1);
						by = qi >= 0 && qj >= 0 && qi < n && qj < n && band[qj * n + qi];
					}
					if (by) {
						l = MIN(l, v);
						u = MAX(u, v);
						continue;
					}
				}
				const Vector3 p(origin.x + (cx * chunk_quads + i) * spacing, v, origin.y + (cz * chunk_quads + j) * spacing);
				const Vector2 r = _relief_at_local(p, true, nullptr, nullptr, nullptr);
				if (Math::is_finite(r.x)) {
					v += float(r.x);
				}
				l = MIN(l, v);
				u = MAX(u, v);
			}
			rlo[j] = l;
			rhi[j] = u;
		});
		for (int j = 0; j < row; j++) {
			lo = MIN(lo, rlo[j]);
			hi = MAX(hi, rhi[j]);
		}
	}
	Dictionary d;
	d["width"] = row;
	d["depth"] = row;
	d["heights"] = h;
	d["min_height"] = lo;
	d["max_height"] = MAX(hi, lo + 0.001f);
	d["fan_blocks"] = true;
	d["keep_heights"] = false;
	c.shape = ps->heightmap_shape_create();
	ps->shape_set_data(c.shape, d);
	c.body = ps->body_create();
	ps->body_set_mode(c.body, PhysicsServer3D::BODY_MODE_STATIC);
	// The shape is centred on its middle sample and one unit per sample: scale it to the spacing.
	const real_t half = chunk_quads * spacing * 0.5f;
	const Vector3 centre(origin.x + cx * chunk_quads * spacing + half, 0.0, origin.y + cz * chunk_quads * spacing + half);
	ps->body_add_shape(c.body, c.shape, Transform3D(Basis().scaled(Vector3(spacing, 1.0, spacing)), centre));
	if (!wall_faces.is_empty()) {
		c.wall_shape = ps->concave_polygon_shape_create();
		Dictionary wd;
		wd["faces"] = wall_faces;
		wd["backface_collision"] = true;
		ps->shape_set_data(c.wall_shape, wd);
		ps->body_add_shape(c.body, c.wall_shape, Transform3D(Basis(), Vector3(origin.x + cx * chunk_quads * spacing, 0.0, origin.y + cz * chunk_quads * spacing)));
	}
	ps->body_set_collision_layer(c.body, collision_layer);
	ps->body_set_collision_mask(c.body, collision_mask);
	if (physics_material.is_valid()) {
		ps->body_set_param(c.body, PhysicsServer3D::BODY_PARAM_FRICTION, physics_material->computed_friction());
		ps->body_set_param(c.body, PhysicsServer3D::BODY_PARAM_BOUNCE, physics_material->computed_bounce());
	}
	ps->body_attach_object_instance_id(c.body, get_instance_id());
	ps->body_set_state(c.body, PhysicsServer3D::BODY_STATE_TRANSFORM, get_global_transform());
	ps->body_set_space(c.body, get_world_3d()->get_space());
	collision_tiles++;
}

void Landscape3D::set_collision_relief(bool p_enable) {
	if (collision_relief == p_enable) {
		return;
	}
	collision_relief = p_enable;
	if (collision_tiles > 0) {
		_free_all_collision(); // built again with or without it
		_update_collision();
	}
}

void Landscape3D::_free_collision(int p_chunk) {
	Chunk &c = chunks[p_chunk];
	if (c.body.is_valid()) {
		PhysicsServer3D::get_singleton()->free_rid(c.body);
		c.body = RID();
		collision_tiles--;
	}
	if (c.shape.is_valid()) {
		PhysicsServer3D::get_singleton()->free_rid(c.shape);
		c.shape = RID();
	}
	if (c.wall_shape.is_valid()) {
		PhysicsServer3D::get_singleton()->free_rid(c.wall_shape);
		c.wall_shape = RID();
	}
}

void Landscape3D::_free_all_collision() {
	for (uint32_t i = 0; i < chunks.size(); i++) {
		_free_collision(int(i));
	}
	collision_tiles = 0;
}

bool Landscape3D::has_chunk_collision(const Vector2i &p_chunk) const {
	ERR_FAIL_COND_V(p_chunk.x < 0 || p_chunk.y < 0 || p_chunk.x >= cw || p_chunk.y >= ch, false);
	return chunks[p_chunk.y * cw + p_chunk.x].body.is_valid();
}

void Landscape3D::set_collision_enabled(bool p_enable) {
	collision_enabled = p_enable;
	if (!p_enable) {
		_free_all_collision();
	}
}

void Landscape3D::set_collision_layer(uint32_t p_layer) {
	collision_layer = p_layer;
	for (Chunk &c : chunks) {
		if (c.body.is_valid()) {
			PhysicsServer3D::get_singleton()->body_set_collision_layer(c.body, p_layer);
		}
	}
}

void Landscape3D::set_collision_mask(uint32_t p_mask) {
	collision_mask = p_mask;
	for (Chunk &c : chunks) {
		if (c.body.is_valid()) {
			PhysicsServer3D::get_singleton()->body_set_collision_mask(c.body, p_mask);
		}
	}
}

void Landscape3D::set_physics_material(const Ref<PhysicsMaterial> &p_material) {
	physics_material = p_material;
	_free_all_collision(); // rebuilt with the new values on the next update
}

void Landscape3D::_free_instances() {
	_free_tile_draws();
	_free_occluder();
	for (Chunk &c : chunks) {
		_free_wall(c);
		if (c.instance.is_valid()) {
			RS::get_singleton()->free_rid(c.instance);
			c.instance = RID();
		}
	}
}

void Landscape3D::_create_instances() {
	if (!is_inside_tree() || get_world_3d().is_null()) {
		return;
	}
	RS *rs = RS::get_singleton();
	const RID scenario = get_world_3d()->get_scenario();
	// The chunks the last pick draws alone (none before the first pick; tiles come back with the next pick).
	for (int di : drawn_chunks) {
		const uint32_t i = uint32_t(di);
		Chunk &c = chunks[i];
		if (c.instance.is_valid() || (i < batched_flag.size() && batched_flag[i])) {
			continue;
		}
		c.instance = rs->instance_create();
		rs->instance_set_scenario(c.instance, scenario);
		rs->instance_set_visible(c.instance, is_visible_in_tree());
		if (c.mesh_key != UINT64_MAX) {
			rs->instance_set_base(c.instance, meshes[c.mesh_key].mesh);
		}
		_sync_wall(int(i));
	}
	_update_transforms();
	_apply_material();
	lods_dirty = true; // tiles come back with the next pick
	occluder_dirty = true;
}

/* Terrain occluder (docs/ideas/far-ring-occlusion-streaming.md, step 1) */

void Landscape3D::_free_occluder() {
	RS *rs = RS::get_singleton();
	if (occluder_instance.is_valid()) {
		rs->free_rid(occluder_instance);
		occluder_instance = RID();
	}
	if (occluder.is_valid()) {
		rs->free_rid(occluder);
		occluder = RID();
	}
	occluder_triangles = 0;
	occ_cells_min.clear();
	occ_dirty_chunks.clear();
	occ_chunk_marked.clear();
}

// A grid of occluder cells, occluder_cell_chunks chunks a side, its vertices on the cell corners. Each vertex sits at
// the lowest ground of every chunk within reach of the cells around it, so a triangle (between its vertices' heights)
// never rises above the ground it covers. The reach adds the relief's horizontal push (about 3.5 cliff_relief or
// bank_relief: a face's drawn point can stand that far from its grid point, as low as the grid there) and a margin for
// the terracettes' steps. A chunk's min_h is the lowest of the heights it draws (all its points when read in full,
// its 4 m grid while not: the drawn mesh then interpolates that grid). Cells over a hole are left open. Rebuilt at
// most once a second as chunks change (the occlusion buffer rebuilds its BVH for each change).
void Landscape3D::_update_occluder(bool p_force) {
	const bool want = terrain_occluder && !occluder_unsupported && !chunks.is_empty() && is_inside_tree() && get_world_3d().is_valid();
	if (!want) {
		if (occluder.is_valid()) {
			_free_occluder();
		}
		return;
	}
	if (!occluder_dirty && occluder.is_valid()) {
		return;
	}
	const uint64_t now = OS::get_singleton()->get_ticks_usec();
	if (!p_force && occluder.is_valid() && now - occluder_built_usec < 1000000) {
		return;
	}
	RS *rs = RS::get_singleton();
	if (occluder.is_null()) {
		occluder = rs->occluder_create();
		if (occluder.is_null()) {
			// No occlusion culling in this build (it needs the raycast module): nothing would ever use the mesh, and
			// a null occluder read as "not built yet" rebuilt it every frame.
			occluder_unsupported = true;
			occ_cells_min.clear();
			return;
		}
		occ_cells_min.clear(); // a new occluder: everything again
	}
	occluder_dirty = false;
	occluder_built_usec = now;
	occluder_builds++;
	const int k = MAX(1, occluder_cell_chunks);
	const real_t csize = chunk_quads * spacing;
	const int ow = (cw + k - 1) / k, oh = (ch + k - 1) / k; // cells
	const real_t reach = 3.5 * MAX(cliff_relief, bank_relief);
	const int rc = int(Math::ceil(reach / csize)); // extra chunks a side for the relief's reach
	const real_t margin = 0.5 + (terracette_relief > 0.0 ? 1.0 : 0.0);
	// The lowest ground per cell (with the reach), and which cells hold a hole. Kept between builds: only the cells a
	// changed chunk reaches are worked out again (chunks marked by _bump_chunk_gen), and the mesh goes to the
	// rendering server, whose occlusion BVH is rebuilt from it, only when a vertex or a hole actually changed.
	auto cell = [&](int ox, int oz, float &r_lo, uint8_t &r_open) {
		float lo = 1e30f;
		bool open = false;
		const int x0 = MAX(0, ox * k - rc), x1 = MIN(cw - 1, ox * k + k - 1 + rc);
		const int z0 = MAX(0, oz * k - rc), z1 = MIN(ch - 1, oz * k + k - 1 + rc);
		for (int z = z0; z <= z1; z++) {
			for (int x = x0; x <= x1; x++) {
				lo = MIN(lo, chunks[z * cw + x].min_h);
			}
		}
		for (int z = oz * k; z < MIN(ch, oz * k + k) && !open; z++) {
			for (int x = ox * k; x < MIN(cw, ox * k + k) && !open; x++) {
				open = chunk_holes.has(z * cw + x);
			}
		}
		r_lo = lo;
		r_open = open;
	};
	const bool full = occ_chunk_marked.size() != chunks.size() || occ_cells_min.size() != uint32_t(ow * oh) || occ_w != ow || occ_rc != rc || occ_k != k || occ_margin != margin;
	bool holes_changed = full;
	LocalVector<int> changed_cells;
	if (full) {
		occ_w = ow;
		occ_rc = rc;
		occ_k = k;
		occ_margin = margin;
		occ_cells_min.resize(ow * oh);
		occ_cells_open.resize(ow * oh);
		TerrainClimate::parallel_for(oh, [&](int oz) {
			for (int ox = 0; ox < ow; ox++) {
				cell(ox, oz, occ_cells_min[oz * ow + ox], occ_cells_open[oz * ow + ox]);
			}
		});
	} else {
		HashSet<int> cells;
		for (const int ci : occ_dirty_chunks) {
			const int cx = ci % cw, cz = ci / cw;
			const int ox0 = MAX(0, (cx - rc) / k - 1), ox1 = MIN(ow - 1, (cx + rc) / k + 1);
			const int oz0 = MAX(0, (cz - rc) / k - 1), oz1 = MIN(oh - 1, (cz + rc) / k + 1);
			for (int oz = oz0; oz <= oz1; oz++) {
				for (int ox = ox0; ox <= ox1; ox++) {
					cells.insert(oz * ow + ox);
				}
			}
		}
		for (const int c : cells) {
			float lo;
			uint8_t open;
			cell(c % ow, c / ow, lo, open);
			if (lo != occ_cells_min[c] || open != occ_cells_open[c]) {
				holes_changed = holes_changed || open != occ_cells_open[c];
				occ_cells_min[c] = lo;
				occ_cells_open[c] = open;
				changed_cells.push_back(c);
			}
		}
	}
	occ_chunk_marked.resize_initialized(chunks.size());
	for (const int ci : occ_dirty_chunks) {
		if (ci < int(occ_chunk_marked.size())) {
			occ_chunk_marked[ci] = 0;
		}
	}
	occ_dirty_chunks.clear();
	// Vertices on the cell corners, each at the lowest of the cells round it; the far edge clamps to the grid.
	const real_t ext_x = (vw - 1) * spacing, ext_z = (vh - 1) * spacing;
	auto vertex = [&](int vx, int vz) {
		float lo = 1e30f;
		for (int dz = -1; dz <= 0; dz++) {
			for (int dx = -1; dx <= 0; dx++) {
				const int cx = vx + dx, cz = vz + dz;
				if (cx >= 0 && cz >= 0 && cx < ow && cz < oh) {
					lo = MIN(lo, occ_cells_min[cz * ow + cx]);
				}
			}
		}
		return Vector3(origin.x + MIN(vx * k * csize, ext_x), lo - margin, origin.y + MIN(vz * k * csize, ext_z));
	};
	bool verts_changed = full;
	if (full) {
		occ_verts.resize((ow + 1) * (oh + 1));
		Vector3 *vp = occ_verts.ptrw();
		for (int vz = 0; vz <= oh; vz++) {
			for (int vx = 0; vx <= ow; vx++) {
				vp[vz * (ow + 1) + vx] = vertex(vx, vz);
			}
		}
	} else {
		Vector3 *vp = occ_verts.ptrw();
		for (const int c : changed_cells) {
			const int ox = c % ow, oz = c / ow;
			for (int vz = oz; vz <= oz + 1; vz++) {
				for (int vx = ox; vx <= ox + 1; vx++) {
					const Vector3 v = vertex(vx, vz);
					if (v != vp[vz * (ow + 1) + vx]) {
						vp[vz * (ow + 1) + vx] = v;
						verts_changed = true;
					}
				}
			}
		}
	}
	const uint64_t t_cells = OS::get_singleton()->get_ticks_usec();
	if (holes_changed) {
		occ_idx.resize(ow * oh * 6);
		int32_t *ip = occ_idx.ptrw();
		int n = 0;
		for (int oz = 0; oz < oh; oz++) {
			for (int ox = 0; ox < ow; ox++) {
				if (occ_cells_open[oz * ow + ox]) {
					continue;
				}
				const int a = oz * (ow + 1) + ox, b = a + 1, c = a + ow + 1, d = c + 1;
				ip[n++] = a;
				ip[n++] = c;
				ip[n++] = b;
				ip[n++] = b;
				ip[n++] = c;
				ip[n++] = d;
			}
		}
		occ_idx.resize(n);
		occluder_triangles = n / 3;
	}
	if (verts_changed || holes_changed) {
		rs->occluder_set_mesh(occluder, occ_verts, occ_idx);
		occluder_uploads++;
	}
	if (occluder_instance.is_null()) {
		occluder_instance = rs->instance_create();
		rs->instance_set_base(occluder_instance, occluder);
		rs->instance_set_scenario(occluder_instance, get_world_3d()->get_scenario());
		rs->instance_set_transform(occluder_instance, get_global_transform());
	}
	last_occluder_usec = double(t_cells - now);
}

// Tests: the occluder as kept (cells worked out again only where chunks changed) against one built from scratch.
// The last pick's quadtree restriction worked out both ways, the worklist and a scan of every tile until nothing
// changes: true when the drawn tiles, their edge masks and the chunks drawn alone are the same. The next update picks
// again from scratch.
bool Landscape3D::check_pick() {
	if (!have_pick_args || tree_depth <= 0) {
		return true;
	}
	auto run = [&](bool p_scan, LocalVector<uint64_t> &r_tiles, LocalVector<int> &r_chunks) {
		for (int i : drawn_chunks) {
			drawn_flag[i] = 0;
		}
		drawn_chunks.clear();
		_pt_clear();
		pick_restrict_scan = p_scan;
		_pick_tiles(last_pick_eye, last_pick_ortho, last_pick_k);
		pick_restrict_scan = false;
		r_tiles.clear();
		for (uint32_t t = 0; t < target_tiles.size(); t++) {
			r_tiles.push_back((uint64_t(target_tiles[t]) << 32) | uint32_t(target_tile_masks[t]));
		}
		r_tiles.sort();
		r_chunks = drawn_chunks;
		r_chunks.sort();
	};
	LocalVector<uint64_t> t_scan, t_work;
	LocalVector<int> c_scan, c_work;
	run(true, t_scan, c_scan);
	run(false, t_work, c_work);
	lods_dirty = true;
	if (t_scan.size() != t_work.size() || c_scan.size() != c_work.size()) {
		return false;
	}
	for (uint32_t i = 0; i < t_scan.size(); i++) {
		if (t_scan[i] != t_work[i]) {
			return false;
		}
	}
	for (uint32_t i = 0; i < c_scan.size(); i++) {
		if (c_scan[i] != c_work[i]) {
			return false;
		}
	}
	return true;
}

// While picks are skipped (the eye within pick_slack of the last pick): a fresh pick from the camera as it is now
// gives the same drawn chunks, levels, edge masks and tiles as the one held. The next update picks again.
bool Landscape3D::check_pick_fresh() {
	Camera3D *cam = _camera();
	if (!cam || !cam->get_viewport() || !have_camera) {
		return true;
	}
	auto snap = [&](LocalVector<uint64_t> &r_out) {
		r_out.clear();
		for (int i : drawn_chunks) {
			if (uint32_t(i) < batched_flag.size() && batched_flag[i]) {
				r_out.push_back((uint64_t(1) << 62) | (uint64_t(i) << 16) | (uint64_t(target_lod[i]) << 8) | uint64_t(target_mask[i] & 0xFF));
			} else {
				r_out.push_back((uint64_t(i) << 16) | (uint64_t(target_lod[i]) << 8) | uint64_t(target_mask[i] & 0xFF));
			}
		}
		for (uint32_t t = 0; t < target_tiles.size(); t++) {
			const uint32_t id = target_tiles[t];
			uint64_t m = uint32_t(target_tile_masks[t]);
			if ((id >> 28) > 0) {
				// A batch: its pieces' masks, hashed.
				const int count = 1 << (2 * int(id >> 28));
				m = hash_murmur3_buffer(target_batch_masks.ptr() + target_tile_masks[t], count);
			}
			r_out.push_back((uint64_t(1) << 63) | (uint64_t(id) << 24) | (m & 0xFFFFFF));
		}
		r_out.sort();
	};
	LocalVector<uint64_t> held, fresh;
	snap(held);
	const real_t slack = pick_slack;
	const Vector3 at = pick_eye;
	_pick_lods(cam->get_global_transform(), cam->get_camera_projection(), cam->get_viewport()->get_visible_rect().size.y);
	snap(fresh);
	pick_slack = slack;
	pick_eye = at;
	lods_dirty = true;
	if (held.size() != fresh.size()) {
		return false;
	}
	for (uint32_t i = 0; i < held.size(); i++) {
		if (held[i] != fresh[i]) {
			return false;
		}
	}
	return true;
}

bool Landscape3D::check_occluder() {
	if (occluder.is_null()) {
		return true;
	}
	_update_occluder(true); // anything pending first
	const PackedVector3Array verts = occ_verts;
	const PackedInt32Array idx = occ_idx;
	occ_cells_min.clear();
	occluder_dirty = true;
	_update_occluder(true);
	return verts == occ_verts && idx == occ_idx;
}

void Landscape3D::set_terrain_occluder(bool p_enable) {
	terrain_occluder = p_enable;
	occluder_dirty = true;
	_update_occluder(true);
}

void Landscape3D::set_occluder_cell_chunks(int p_chunks) {
	occluder_cell_chunks = CLAMP(p_chunks, 1, 64);
	occluder_dirty = true;
	_update_occluder(true);
}

void Landscape3D::_update_transforms() {
	const Transform3D xf = is_inside_tree() ? get_global_transform() : Transform3D();
	for (uint32_t i = 0; i < chunks.size(); i++) {
		if (chunks[i].instance.is_valid()) {
			const Vector3 corner(origin.x + (i % cw) * chunk_quads * spacing, 0.0, origin.y + (i / cw) * chunk_quads * spacing);
			RS::get_singleton()->instance_set_transform(chunks[i].instance, xf * Transform3D(Basis(), corner));
		}
		if (chunks[i].wall_instance.is_valid()) {
			const Vector3 corner(origin.x + (i % cw) * chunk_quads * spacing, 0.0, origin.y + (i / cw) * chunk_quads * spacing);
			RS::get_singleton()->instance_set_transform(chunks[i].wall_instance, xf * Transform3D(Basis(), corner));
		}
	}
	for (const KeyValue<uint32_t, TileDraw> &kv : tile_draws) {
		if (kv.value.instance.is_valid()) {
			RS::get_singleton()->instance_set_transform(kv.value.instance, xf * Transform3D(Basis(), _tile_corner(int((kv.key >> 24) & 15), int(kv.key & 0xFFFFFF))));
		}
	}
	if (occluder_instance.is_valid()) {
		RS::get_singleton()->instance_set_transform(occluder_instance, xf);
	}
}

void Landscape3D::_apply_material() {
	RS *rs = RS::get_singleton();
	for (Chunk &c : chunks) {
		if (c.instance.is_valid()) {
			_set_ground_material(c.instance, material);
			rs->instance_geometry_set_color_material(c.instance, RID());
			c.shade.on = 0;
			rs->instance_geometry_set_cast_shadows_setting(c.instance, cast_shadows ? RSE::SHADOW_CASTING_SETTING_ON : RSE::SHADOW_CASTING_SETTING_OFF);
		}
		if (c.wall_instance.is_valid()) {
			rs->instance_geometry_set_cast_shadows_setting(c.wall_instance, cast_shadows ? RSE::SHADOW_CASTING_SETTING_ON : RSE::SHADOW_CASTING_SETTING_OFF);
		}
	}
	for (KeyValue<uint32_t, TileDraw> &kv : tile_draws) {
		if (kv.value.instance.is_valid()) {
			_set_ground_material(kv.value.instance, material);
			rs->instance_geometry_set_color_material(kv.value.instance, RID());
			kv.value.shade.on = 0;
			rs->instance_geometry_set_cast_shadows_setting(kv.value.instance, cast_shadows ? RSE::SHADOW_CASTING_SETTING_ON : RSE::SHADOW_CASTING_SETTING_OFF);
		}
	}
}

Camera3D *Landscape3D::_camera() const {
	if (!is_inside_tree()) {
		return nullptr;
	}
	if (!camera_path.is_empty()) {
		return Object::cast_to<Camera3D>(get_node_or_null(camera_path));
	}
#ifdef TOOLS_ENABLED
	if (Engine::get_singleton()->is_editor_hint() && EditorInterface::get_singleton()) {
		SubViewport *vp = EditorInterface::get_singleton()->get_editor_viewport_3d(0);
		return vp ? vp->get_camera_3d() : nullptr;
	}
#endif
	return get_viewport() ? get_viewport()->get_camera_3d() : nullptr;
}

// The level of the piece drawing a chunk: its own where drawn alone, else the drawn tile's over it.
int Landscape3D::_ext_of(int p_chunk) const {
	if (drawn_flag[p_chunk]) {
		return target_lod[p_chunk];
	}
	const int x = p_chunk % cw, z = p_chunk / cw;
	for (int d = 1; d <= tree_depth; d++) {
		if (_pt_has((uint32_t(d) << 24) | uint32_t((z >> d) * tile_w[d] + (x >> d)))) {
			return levels - 1 + d;
		}
	}
	return target_lod[p_chunk];
}

// The level drawn over the quadtree cell (p_depth, p_x, p_z) when one piece covers it whole (a tile at its depth or
// above, or at depth 0 the chunk drawn alone), else -1 (finer pieces share it).
int Landscape3D::_cell_level(int p_depth, int p_x, int p_z) const {
	for (int d = MAX(p_depth, 1); d <= tree_depth; d++) {
		const int s = d - p_depth;
		if (_pt_has((uint32_t(d) << 24) | uint32_t((p_z >> s) * tile_w[d] + (p_x >> s)))) {
			return levels - 1 + d;
		}
	}
	if (p_depth == 0 && drawn_flag[p_z * cw + p_x]) {
		return target_lod[p_z * cw + p_x];
	}
	return -1;
}

void Landscape3D::_touch(int p_chunk) {
	if (!touched_flag[p_chunk]) {
		touched_flag[p_chunk] = 1;
		touched.push_back(p_chunk);
	}
}

// lod_error at the quality level's geometry scale, the one every mesh's LOD threshold takes
// (rendering/mesh_lod/lod_change/quality_scale: RenderingQuality's geometry level). Only upwards: Ultra's 0 means
// "every mesh whole", which for ground to the horizon would be the full grid; lod_error is its finest. True when it
// changed.
bool Landscape3D::_read_lod_quality() {
	const real_t e = lod_error * MAX(real_t(GLOBAL_GET_CACHED(double, "rendering/mesh_lod/lod_change/quality_scale")), real_t(1.0));
	const bool changed = e != lod_error_now;
	lod_error_now = e;
	return changed;
}

// Picks a level and edge mask per drawn chunk (target_lod, target_mask), the quadtree tiles drawn (target_tiles),
// and marks in need which unread chunks the view needs read in full. Returns true when every target mesh is built.
//
// The work follows the view, not the world: top-down through the quadtree, a tile whose worst chunk error at the
// tile's nearest point is under the stricter threshold has every chunk at its coarsest level whatever it showed
// before, so only the chunks in the other tiles are picked one by one ("active"). Per-chunk arrays hold their
// defaults (coarsest level, no mask, unread or read) everywhere else and only the entries touched are reset.
bool Landscape3D::_pick_lods(const Transform3D &p_camera, const Projection &p_projection, real_t p_viewport_height) {
	uint64_t pt = OS::get_singleton()->get_ticks_usec();
	auto mark = [&](int p_part) { // pick_parts_usec: where a pick's time goes
		const uint64_t now = OS::get_singleton()->get_ticks_usec();
		pick_parts[p_part] = double(now - pt);
		pt = now;
	};
	const Transform3D inv = is_inside_tree() ? get_global_transform().affine_inverse() : Transform3D();
	const Vector3 eye = inv.xform(p_camera.origin);
	const bool ortho = p_projection.is_orthogonal();
	// The StreamingSource3D views driving SYSTEM_TERRAIN besides the camera (docs/ideas/world-links.md, "Streaming
	// sources"): a chunk's level and reads go by its distance to the nearest of them all (the finest any viewer
	// needs), at the camera's pixels per metre; what is drawn is still culled by the camera's frustum. A source moves
	// on its own, so with any the pick is made again every update (no eye slack).
	StreamingViews terrain_views;
	if (is_inside_tree()) {
		terrain_views.read(StreamingSource3D::SYSTEM_TERRAIN, 0.0, nullptr, inv);
	}
	auto view_dist = [&](const Vector3 &p_lo, const Vector3 &p_hi) {
		real_t d = (eye.clamp(p_lo, p_hi) - eye).length();
		for (const StreamingView &v : terrain_views.views) {
			d = MIN(d, v.distance_to(v.from.clamp(p_lo, p_hi)));
			if (v.to != v.from) {
				d = MIN(d, v.distance_to(v.to.clamp(p_lo, p_hi)));
			}
		}
		return d;
	};
	// Pixels per metre at distance 1 (perspective) or anywhere (orthogonal).
	const real_t k = Math::abs(p_projection.columns[1][1]) * p_viewport_height * 0.5;
	if (k != view_k || ortho != view_ortho) {
		view_k = k;
		view_ortho = ortho;
		_publish_cliff_relief(!is_inside_tree());
	}
	pick_slack = real_t(1e30); // an orthogonal view's decisions do not depend on the eye: none lowers it
	if (!terrain_views.is_empty() && !ortho) {
		pick_slack = 0.0; // the sources move on their own
	}
	pick_eye = eye;
	_read_lod_quality();
	const real_t inv_err = lod_error_now > 0.0 ? real_t(1.0) / lod_error_now : real_t(0.0);
	const real_t size = chunk_quads * spacing;
	const int n = int(chunks.size());
	const int coarsest = levels - 1;
	LocalVector<int> &want = target_lod;
	if (int(touched_flag.size()) != n || int(want.size()) != n || int(drawn_flag.size()) != n) {
		want.resize(n);
		target_mask.resize(n);
		raw_l.resize(n);
		need.resize(n);
		last_scale.resize(n);
		touched_flag.resize(n);
		drawn_flag.resize(n);
		for (int i = 0; i < n; i++) {
			want[i] = coarsest;
			target_mask[i] = 0;
			raw_l[i] = coarsest;
			need[i] = chunks[i].fine ? 0 : 1;
			last_scale[i] = 0.0;
			touched_flag[i] = 0;
			drawn_flag[i] = 0;
		}
		touched.clear();
		drawn_chunks.clear();
	}
	for (int i : touched) {
		want[i] = coarsest;
		target_mask[i] = 0;
		raw_l[i] = coarsest;
		need[i] = chunks[i].fine ? 0 : 1;
		last_scale[i] = 0.0;
		touched_flag[i] = 0;
	}
	touched.clear();
	for (int i : drawn_chunks) {
		drawn_flag[i] = 0;
	}
	drawn_chunks.clear();
	_pt_clear();
	need_list.clear();
	mark(0); // reset of the last pick's chunks

	// The chunks picked one by one.
	LocalVector<int> active;
	const bool tree = tree_depth > 0 && coarsest >= COARSE;
	if (tree) {
		TileSet &holed = pick_holed;
		holed.clear();
		for (const KeyValue<int, LocalVector<uint8_t>> &kv : chunk_holes) {
			for (int d = 1; d <= tree_depth; d++) {
				holed.insert((uint32_t(d) << 24) | uint32_t(((kv.key / cw) >> d) * tile_w[d] + ((kv.key % cw) >> d)));
			}
		}
		LocalVector<uint32_t> stack;
		for (int ti = 0; ti < int(tiles[tree_depth].size()); ti++) {
			stack.push_back((uint32_t(tree_depth) << 24) | uint32_t(ti));
		}
		while (!stack.is_empty()) {
			const uint32_t id = stack[stack.size() - 1];
			stack.resize(stack.size() - 1);
			const int d = int(id >> 24), ti = int(id & 0xFFFFFF);
			const int tx = ti % tile_w[d], tz = ti / tile_w[d];
			const Tile &t = tiles[d][ti];
			const real_t tsize = size * real_t(1 << d);
			const Vector3 lo(origin.x + tx * tsize, t.min_h, origin.y + tz * tsize);
			const Vector3 hi(lo.x + tsize, t.max_h, lo.z + tsize);
			const real_t dist = view_dist(lo, hi);
			const real_t scale = ortho ? k : k / MAX(dist, real_t(0.001));
			const bool hole = holed.has(id);
			if (!ortho && !hole) {
				_slack(dist, t.cmax * k * inv_err / 0.7);
			}
			if (!hole && t.cmax * scale <= lod_error_now * 0.7) {
				continue; // every chunk at its coarsest: the defaults
			}
			if (d == 1) {
				for (int c = 0; c < 4; c++) {
					const int x = 2 * tx + (c & 1), z = 2 * tz + (c >> 1);
					if (x < cw && z < ch) {
						active.push_back(z * cw + x);
					}
				}
				continue;
			}
			for (int c = 0; c < 4; c++) {
				const int x = 2 * tx + (c & 1), z = 2 * tz + (c >> 1);
				if (x < tile_w[d - 1] && z < tile_h[d - 1]) {
					stack.push_back((uint32_t(d - 1) << 24) | uint32_t(z * tile_w[d - 1] + x));
				}
			}
		}
	} else {
		active.resize(n);
		for (int i = 0; i < n; i++) {
			active[i] = i;
		}
	}
	mark(1); // the tree walk to the active chunks
	for (int i : active) {
		_touch(i);
		Chunk &c = chunks[i];
		const int x = i % cw, z = i / cw;
		// Chunks not read in full hold their neighbours at most one level finer: COARSE where unread, one under
		// that next to an unread one.
		int fl = c.fine ? 0 : COARSE;
		if (fl == 0 && ((z > 0 && !chunks[i - cw].fine) || (x < cw - 1 && !chunks[i + 1].fine) || (z < ch - 1 && !chunks[i + cw].fine) || (x > 0 && !chunks[i - 1].fine))) {
			fl = COARSE - 1;
		}
		const Vector3 lo(origin.x + x * size, c.min_h, origin.y + z * size);
		const Vector3 hi(lo.x + size, c.max_h, lo.z + size);
		const real_t dist = view_dist(lo, hi);
		const real_t scale = ortho ? k : k / MAX(dist, real_t(0.001));
		last_scale[i] = scale;
		int loose = 0, strict = 0;
		if (!ortho) {
			// Every threshold this chunk's level, reads and relief compare against.
			const real_t ke = k * inv_err;
			for (int l = 1; l < levels; l++) {
				_slack(dist, c.error[l] * ke);
				_slack(dist, c.error[l] * ke / 0.7);
			}
			_slack(dist, c.error[COARSE] * ke / FIRST_VIEW_SLACK);
			_slack(dist, MAX(cliff_relief, bank_relief) * ke / 0.5);
			_slack(dist, k * RELIEF_FADE_M);
		}
		for (int l = 1; l < levels; l++) {
			const real_t px = c.error[l] * scale;
			if (px <= lod_error_now) {
				loose = l;
			}
			if (px <= lod_error_now * 0.7) {
				strict = l;
			}
		}
		raw_l[i] = loose;
		if (loose <= COARSE && !c.page.is_empty()) {
			c.page_used = frame; // drawn near its 4 m level or finer: keep its page
		}
		const int cur = c.mesh_key == UINT64_MAX ? loose : c.lod;
		want[i] = MAX(loose < cur ? loose : (strict > cur ? strict : cur), fl);
		if (c.fine && chunk_holes.has(i)) {
			want[i] = 0; // a hole keeps its shape at any distance
		}
	}
	mark(2); // each active chunk's level
	// Neighbours at most one level apart; the finer side wins (never below the floor: a neighbour sits at or above
	// its own floor, which is at most one under this one's). Spreads from the active chunks only.
	{
		LocalVector<int> queue;
		queue.reserve(active.size());
		for (int i : active) {
			queue.push_back(i);
		}
		for (uint32_t q = 0; q < queue.size(); q++) {
			const int i = queue[q];
			const int x = i % cw, z = i / cw;
			const int nb[4] = { z > 0 ? i - cw : -1, x < cw - 1 ? i + 1 : -1, z < ch - 1 ? i + cw : -1, x > 0 ? i - 1 : -1 };
			for (int sd = 0; sd < 4; sd++) {
				if (nb[sd] >= 0 && want[nb[sd]] > want[i] + 1) {
					_touch(nb[sd]);
					want[nb[sd]] = want[i] + 1;
					queue.push_back(nb[sd]);
				}
			}
		}
	}
	mark(3); // the one-level restriction
	// What the view needs read (2): an unread chunk it wants finer than COARSE, and one next to a chunk it wants at
	// level 0 (which could not sit next to it otherwise); 3 where the 4 m grid would be off by FIRST_VIEW_SLACK
	// times lod_error. The estimates are upper bounds, so reading never asks for more.
	for (int i : active) {
		need[i] = chunks[i].fine ? 0 : (raw_l[i] < COARSE ? (chunks[i].error[COARSE] * last_scale[i] > lod_error_now * FIRST_VIEW_SLACK ? 3 : 2) : 1);
		if (!chunks[i].fine && chunk_holes.has(i)) {
			need[i] = 3;
		}
	}
	for (int i : active) {
		if (raw_l[i] >= 1) {
			continue;
		}
		const int x = i % cw, z = i / cw;
		const int nb[4] = { z > 0 ? i - cw : -1, x < cw - 1 ? i + 1 : -1, z < ch - 1 ? i + cw : -1, x > 0 ? i - 1 : -1 };
		for (int sd = 0; sd < 4; sd++) {
			if (nb[sd] >= 0 && need[nb[sd]] == 1) {
				_touch(nb[sd]);
				need[nb[sd]] = 2;
			}
		}
	}
	for (int i : touched) {
		if (need[i] >= 2) {
			need_list.push_back(i);
		}
	}

	mark(4); // what to read
	// The quadtree: which pieces are drawn.
	if (tree) {
		have_pick_args = true;
		last_pick_eye = eye;
		last_pick_ortho = ortho;
		last_pick_k = k;
		_pick_tiles(eye, ortho, k);
	} else {
		target_tiles.clear();
		target_tile_masks.clear();
		for (int i = 0; i < n; i++) {
			drawn_chunks.push_back(i);
			drawn_flag[i] = 1;
		}
	}

	mark(5); // the drawn tiles
	for (int i : drawn_chunks) {
		_touch(i);
		const int x = i % cw, z = i / cw;
		const int l = want[i];
		int mask = 0;
		if (z > 0 && _ext_of(i - cw) > l) {
			mask |= 1;
		}
		if (x < cw - 1 && _ext_of(i + 1) > l) {
			mask |= 2;
		}
		if (z < ch - 1 && _ext_of(i + cw) > l) {
			mask |= 4;
		}
		if (x > 0 && _ext_of(i - 1) > l) {
			mask |= 8;
		}
		// Cliff relief on the finest chunks where it spans half the pixel error or more, and only where a pixel
		// spans under 0.6 m (the thinnest spacing, 2.4 m, 4 pixels or more): past that the material has already
		// faded the beds and joints out of its normals into its roughness (LEADR filtering, Dupuy et al. 2013; Paulo's
		// pick, 3 Dec), and the displaced lips left in the mesh still drew a fine horizontal hatch through its shadows
		// and occlusion. Sides next to a chunk without it keep their edges (bits 5 to 8), like sides next to a
		// coarser one.
		auto rel = [&](int p_i) { return !(breakline_levels > 0 && chunk_bl.has(p_i)) && MAX(cliff_relief, bank_relief) * last_scale[p_i] >= lod_error_now * 0.5 && last_scale[p_i] * RELIEF_FADE_M >= 1.0; };
		if (l < breakline_levels && chunk_bl.has(i)) {
			// Breaklines at the near levels (no cliff relief on these chunks: the lines are the hard edges). A side
			// whose neighbour is drawn without lines closes the walls on it.
			mask |= MASK_LINES;
			const int nbi[4] = { z > 0 ? i - cw : -1, x < cw - 1 ? i + 1 : -1, z < ch - 1 ? i + cw : -1, x > 0 ? i - 1 : -1 };
			for (int sd = 0; sd < 4; sd++) {
				if (nbi[sd] >= 0 && (_ext_of(nbi[sd]) >= breakline_levels || !chunk_bl.has(nbi[sd]))) {
					mask |= MASK_LINES_SIDE << sd;
				}
			}
		} else if ((cliff_relief > 0.0 || bank_relief > 0.0) && l == 0 && rel(i)) {
			mask |= 16;
			const int nbi[4] = { z > 0 ? i - cw : -1, x < cw - 1 ? i + 1 : -1, z < ch - 1 ? i + cw : -1, x > 0 ? i - 1 : -1 };
			for (int sd = 0; sd < 4; sd++) {
				if (nbi[sd] >= 0 && !(want[nbi[sd]] == 0 && rel(nbi[sd]))) {
					mask |= 32 << sd;
				}
			}
		}
		target_mask[i] = mask;
	}
	mark(6); // edge masks
	_batch_draws();
	mark(7); // batches
	bool ready = true;
	for (int i : drawn_chunks) {
		if (!batched_flag[i] && !meshes.has(_mesh_key(i, target_lod[i], target_mask[i]))) {
			ready = false;
			break;
		}
	}
	for (uint32_t t = 0; t < target_tiles.size() && ready; t++) {
		ready = meshes.has(_draw_key(target_tiles[t], target_tile_masks[t]));
	}
	mark(8); // ready check
	return ready;
}

// Fewer draws (docs/ideas/steep-ranges.md, "Fewer draws"): four sibling pieces drawn at the same depth (chunks at
// their coarsest level, or tiles) become one batch over their parent cell, and four sibling batches of the same
// size one batch again, up to batch_quads quads a side. A batch draws its pieces' own triangles with their own edge
// masks on one vertex grid, so nothing on screen changes but the instance count. Chunks with holes or cliff relief
// draw alone. The restriction and the masks are picked before this, from the pieces.
void Landscape3D::_batch_draws() {
	for (int i : batched_list) {
		batched_flag[i] = 0;
	}
	batched_list.clear();
	target_batch_masks.clear();
	if (batched_flag.size() != chunks.size()) {
		batched_flag.clear();
		batched_flag.resize_initialized(chunks.size());
	}
	const int tl = levels - 1;
	const int n = chunk_quads >> tl;
	if (batch_quads <= 0 || tree_depth < 1 || tl < COARSE || n <= 0 || !lod_tree) {
		return;
	}
	int kmax = 0;
	while (kmax < 7 && (n << (kmax + 1)) <= batch_quads) {
		kmax++;
	}
	if (kmax == 0) {
		return;
	}
	// Per depth: the pieces and batches there (units), found by cell through a dense slot grid (-1 where none;
	// only the entries set are reset), so the pass is a few array reads per piece.
	struct Unit {
		uint32_t cell = 0;
		int k = 0;
		uint32_t off = 0; // its pieces' masks in pool, row-major
		int target = -1; // a tile drawn alone: its target_tiles entry
		bool alive = true;
	};
	static_assert(MAX_TREE_DEPTH + 1 == 16, "batch_slot holds one grid per depth");
	LocalVector<Unit> units[MAX_TREE_DEPTH + 1];
	for (int a = 0; a <= tree_depth; a++) {
		const uint32_t cells = a == 0 ? uint32_t(cw * ch) : tiles[a].size();
		if (batch_slot[a].size() != cells) {
			batch_slot[a].clear();
			batch_slot[a].resize(cells);
			for (uint32_t c = 0; c < cells; c++) {
				batch_slot[a][c] = -1;
			}
		}
	}
	LocalVector<uint8_t> pool;
	for (int i : drawn_chunks) {
		if (target_lod[i] == tl && target_mask[i] < 16 && !chunk_holes.has(i)) {
			batch_slot[0][i] = int(units[0].size());
			units[0].push_back(Unit{ uint32_t(i), 0, pool.size(), -1, true });
			pool.push_back(uint8_t(target_mask[i]));
		}
	}
	for (uint32_t t = 0; t < target_tiles.size(); t++) {
		const int a = int((target_tiles[t] >> 24) & 15);
		const uint32_t cell = target_tiles[t] & 0xFFFFFF;
		batch_slot[a][cell] = int(units[a].size());
		units[a].push_back(Unit{ cell, 0, pool.size(), int(t), true });
		pool.push_back(uint8_t(target_tile_masks[t]));
	}
	LocalVector<uint8_t> merged;
	merged.resize_initialized(target_tiles.size());
	LocalVector<uint32_t> batch_ids;
	LocalVector<int> batch_offs;
	for (int a = 0; a <= tree_depth; a++) {
		const int wa = a == 0 ? cw : tile_w[a], ha = a == 0 ? ch : tile_h[a];
		LocalVector<int> &slot = batch_slot[a];
		if (a < tree_depth) {
			for (uint32_t u = 0; u < units[a].size(); u++) {
				const Unit un = units[a][u];
				if (!un.alive || un.k >= kmax) {
					continue;
				}
				const int x0 = int(un.cell % wa) & ~1, z0 = int(un.cell / wa) & ~1;
				int c4[4];
				bool ok = true;
				for (int c = 0; c < 4 && ok; c++) {
					const int cx = x0 + (c & 1), cz = z0 + (c >> 1);
					c4[c] = cx < wa && cz < ha ? slot[cz * wa + cx] : -1;
					ok = c4[c] >= 0 && units[a][c4[c]].alive && units[a][c4[c]].k == un.k;
				}
				if (!ok) {
					continue;
				}
				const int m = 1 << un.k;
				const uint32_t off = pool.size();
				pool.resize(off + 4 * m * m);
				for (int c = 0; c < 4; c++) {
					Unit &ch4 = units[a][c4[c]];
					ch4.alive = false;
					for (int j = 0; j < m; j++) {
						memcpy(pool.ptr() + off + ((c >> 1) * m + j) * 2 * m + (c & 1) * m, pool.ptr() + ch4.off + j * m, m);
					}
				}
				const uint32_t p = uint32_t((z0 >> 1) * tile_w[a + 1] + (x0 >> 1));
				batch_slot[a + 1][p] = int(units[a + 1].size());
				units[a + 1].push_back(Unit{ p, un.k + 1, off, -1, true });
			}
		}
		// What stays at this depth: pieces drawn alone (k = 0) as picked; batches drawn here.
		for (const Unit &un : units[a]) {
			if (!un.alive || un.k == 0) {
				continue;
			}
			const int k = un.k;
			const int b = a - k;
			const int x0 = int(un.cell % wa) << k, z0 = int(un.cell / wa) << k;
			const int wb = b == 0 ? cw : tile_w[b];
			for (int z = z0; z < z0 + (1 << k); z++) {
				for (int x = x0; x < x0 + (1 << k); x++) {
					if (b == 0) {
						batched_flag[z * cw + x] = 1;
						batched_list.push_back(z * cw + x);
					} else {
						merged[units[b][batch_slot[b][z * wb + x]].target] = 1;
					}
				}
			}
			batch_ids.push_back((uint32_t(k) << 28) | (uint32_t(a) << 24) | un.cell);
			batch_offs.push_back(int(target_batch_masks.size()));
			const int count = 1 << (2 * k);
			const uint32_t to = target_batch_masks.size();
			target_batch_masks.resize(to + count);
			memcpy(target_batch_masks.ptr() + to, pool.ptr() + un.off, count);
		}
	}
	for (int a = 0; a <= tree_depth; a++) {
		for (const Unit &un : units[a]) {
			batch_slot[a][un.cell] = -1;
		}
	}
	uint32_t w = 0;
	for (uint32_t t = 0; t < target_tiles.size(); t++) {
		if (!merged[t]) {
			target_tiles[w] = target_tiles[t];
			target_tile_masks[w] = target_tile_masks[t];
			w++;
		}
	}
	target_tiles.resize(w);
	target_tile_masks.resize(w);
	for (uint32_t g = 0; g < batch_ids.size(); g++) {
		target_tiles.push_back(batch_ids[g]);
		target_tile_masks.push_back(batch_offs[g]);
	}
}

// Top-down from the roots: a tile is drawn whole when every chunk under it is at its coarsest level and the tile's
// error at its nearest point projects under lod_error (0.7 of it to start drawing one: the chunks' hysteresis);
// else its four children are tried, and below depth 1 its chunks draw themselves. Then drawn tiles split until
// every drawn piece is within one level of its neighbours (a restricted quadtree), so each tile side meets one
// coarser tile, one of its own size or two finer pieces, and the finer side drops its odd edge vertices as chunk
// edges do.
void Landscape3D::_pick_tiles(const Vector3 &p_eye, bool p_ortho, real_t p_k) {
	target_tiles.clear();
	target_tile_masks.clear();
	uint64_t tt = OS::get_singleton()->get_ticks_usec();
	auto tmark = [&](int p_part) { // pick_parts_usec 9..12: the tile pick's own parts
		const uint64_t now = OS::get_singleton()->get_ticks_usec();
		pick_parts[p_part] = double(now - tt);
		tt = now;
	};
	// Tiles that cannot merge: a chunk under them finer than its coarsest, or with holes.
	TileSet &bad = pick_bad;
	bad.clear();
	auto mark = [&](int p_chunk) {
		const int x = p_chunk % cw, z = p_chunk / cw;
		for (int d = 1; d <= tree_depth; d++) {
			const uint32_t id = (uint32_t(d) << 24) | uint32_t((z >> d) * tile_w[d] + (x >> d));
			if (bad.has(id)) {
				break; // its ancestors are marked already
			}
			bad.insert(id);
		}
	};
	for (int i : touched) {
		if (target_lod[i] < levels - 1) {
			mark(i);
		}
	}
	for (const KeyValue<int, LocalVector<uint8_t>> &kv : chunk_holes) {
		mark(kv.key);
	}
	auto draw_chunks_of = [&](int p_d, int p_ti) {
		const int x0 = (p_ti % tile_w[p_d]) << p_d, z0 = (p_ti / tile_w[p_d]) << p_d;
		for (int z = z0; z < MIN(z0 + (1 << p_d), ch); z++) {
			for (int x = x0; x < MIN(x0 + (1 << p_d), cw); x++) {
				const int i = z * cw + x;
				if (!drawn_flag[i]) {
					drawn_flag[i] = 1;
					drawn_chunks.push_back(i);
				}
			}
		}
	};
	tmark(9); // tiles that cannot merge
	const real_t chunk_size = chunk_quads * spacing;
	LocalVector<uint32_t> stack;
	for (int ti = 0; ti < int(tiles[tree_depth].size()); ti++) {
		stack.push_back((uint32_t(tree_depth) << 24) | uint32_t(ti));
	}
	LocalVector<uint32_t> drawn;
	while (!stack.is_empty()) {
		const uint32_t id = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		const int d = int(id >> 24), ti = int(id & 0xFFFFFF);
		const int tx = ti % tile_w[d], tz = ti / tile_w[d];
		const Tile &t = tiles[d][ti];
		bool draw = false;
		if (t.inside && !bad.has(id)) {
			const real_t tsize = chunk_size * real_t(1 << d);
			const Vector3 lo(origin.x + tx * tsize, t.min_h, origin.y + tz * tsize);
			const Vector3 hi(lo.x + tsize, t.max_h, lo.z + tsize);
			const real_t dist = (p_eye.clamp(lo, hi) - p_eye).length();
			const real_t scale = p_ortho ? p_k : p_k / MAX(dist, real_t(0.001));
			const real_t thr = shown_tiles.has(id) ? lod_error_now : lod_error_now * 0.7;
			if (!p_ortho && thr > 0.0) {
				_slack(dist, (t.geo + t.cerr) * p_k / thr);
			}
			draw = (t.geo + t.cerr) * scale <= thr;
		}
		if (draw) {
			drawn.push_back(id);
			_pt_insert(id);
			continue;
		}
		if (d == 1) {
			draw_chunks_of(1, ti);
			continue;
		}
		for (int c = 0; c < 4; c++) {
			const int x = 2 * tx + (c & 1), z = 2 * tz + (c >> 1);
			if (x < tile_w[d - 1] && z < tile_h[d - 1]) {
				stack.push_back((uint32_t(d - 1) << 24) | uint32_t(z * tile_w[d - 1] + x));
			}
		}
	}
	tmark(10); // the walk
	// Restrict: a drawn tile next to a piece more than one level finer splits (its children are drawn: tiles one
	// level finer, or at depth 1 its chunks at their own level, the coarsest). Balanced as a worklist (de Berg et al.,
	// "Computational Geometry", ch. 14, balancing a quadtree): each tile is checked once, and again only when a
	// neighbour splits; the minimal balanced tree is unique, so this gives what checking every tile until nothing
	// changes gives (pick_restrict_scan, check_pick()) at a fraction of the lookups.
	LocalVector<uint8_t> gone;
	gone.resize(drawn.size());
	memset(gone.ptr(), 0, gone.size());
	const int ox[4] = { 0, 1, 0, -1 }, oz[4] = { -1, 0, 1, 0 };
	// Whether the drawn tile k must split: a side's neighbour cell of its size is neither covered whole (this level
	// or coarser) nor split once into two cells each covered whole one level finer.
	auto must_split = [&](uint32_t p_k) {
		const uint32_t id = drawn[p_k];
		const int d = int(id >> 24), ti = int(id & 0xFFFFFF);
		const int e = levels - 1 + d;
		const int tx0 = ti % tile_w[d], tz0 = ti / tile_w[d];
		for (int sd = 0; sd < 4; sd++) {
			const int nx = tx0 + ox[sd], nz = tz0 + oz[sd];
			const int nw = d == 0 ? cw : tile_w[d], nh = d == 0 ? ch : tile_h[d];
			if (nx < 0 || nz < 0 || nx >= nw || nz >= nh) {
				continue;
			}
			if (_cell_level(d, nx, nz) >= 0) {
				continue;
			}
			for (int c = 0; c < 2; c++) {
				int cx = 2 * nx, cz = 2 * nz;
				if (sd == 0) {
					cx += c, cz += 1;
				} else if (sd == 1) {
					cz += c;
				} else if (sd == 2) {
					cx += c;
				} else {
					cx += 1, cz += c;
				}
				const int cwd = d - 1 == 0 ? cw : tile_w[d - 1], chd = d - 1 == 0 ? ch : tile_h[d - 1];
				if (cx >= cwd || cz >= chd) {
					continue;
				}
				if (_cell_level(d - 1, cx, cz) < e - 1) {
					return true;
				}
			}
		}
		return false;
	};
	auto split = [&](uint32_t p_k, LocalVector<uint32_t> *r_new) {
		const uint32_t id = drawn[p_k];
		const int d = int(id >> 24), ti = int(id & 0xFFFFFF);
		gone[p_k] = 1;
		_pt_erase(id);
		const int tx = ti % tile_w[d], tz = ti / tile_w[d];
		if (d == 1) {
			draw_chunks_of(1, ti);
			return;
		}
		for (int c = 0; c < 4; c++) {
			const uint32_t cid = (uint32_t(d - 1) << 24) | uint32_t((2 * tz + (c >> 1)) * tile_w[d - 1] + 2 * tx + (c & 1));
			if (r_new) {
				r_new->push_back(drawn.size());
			}
			drawn.push_back(cid);
			gone.push_back(0);
			_pt_insert(cid);
		}
	};
	if (pick_restrict_scan) {
		bool changed = true;
		while (changed) {
			changed = false;
			for (uint32_t k = 0; k < drawn.size(); k++) {
				if (!gone[k] && must_split(k)) {
					split(k, nullptr);
					changed = true;
				}
			}
		}
	} else {
		pick_counts[0] = pick_counts[1] = 0;
		pick_counts[2] = drawn.size();
		// Drawn tile id -> its index in drawn, as a dense grid per depth (-1 where none; only the entries set are
		// reset): a hash map of the ~20,000 walked tiles cost more than the checks themselves.
		auto where_set = [&](uint32_t p_id, int32_t p_k) {
			const uint32_t d = p_id >> 24, i = p_id & 0xFFFFFF;
			LocalVector<int32_t> &g = where_grid[d];
			if (g.size() <= i) {
				const uint32_t old = g.size();
				g.resize(MAX(i + 1, tiles[d].size()));
				for (uint32_t j = old; j < g.size(); j++) {
					g[j] = -1;
				}
			}
			g[i] = p_k;
		};
		auto where_get = [&](uint32_t p_id) -> int32_t {
			const uint32_t d = p_id >> 24, i = p_id & 0xFFFFFF;
			return i < where_grid[d].size() ? where_grid[d][i] : -1;
		};
		LocalVector<uint32_t> work;
		LocalVector<uint8_t> queued;
		queued.resize(drawn.size());
		for (uint32_t k = 0; k < drawn.size(); k++) {
			where_set(drawn[k], int32_t(k));
			work.push_back(k);
			queued[k] = 1;
		}
		LocalVector<uint32_t> fresh;
		while (!work.is_empty()) {
			const uint32_t k = work[work.size() - 1];
			work.resize(work.size() - 1);
			queued[k] = 0;
			pick_counts[0]++;
			if (gone[k] || !must_split(k)) {
				continue;
			}
			pick_counts[1]++;
			const uint32_t id = drawn[k];
			const int d = int(id >> 24), ti = int(id & 0xFFFFFF);
			const int tx0 = ti % tile_w[d], tz0 = ti / tile_w[d];
			where_set(id, -1);
			fresh.clear();
			split(k, &fresh);
			queued.resize(drawn.size());
			for (const uint32_t f : fresh) {
				where_set(drawn[f], int32_t(f));
				queued[f] = 1;
				work.push_back(f);
			}
			// The pieces now beside finer ones: the drawn tiles of this size or coarser over each side's neighbour
			// cell (finer neighbours only ever gain a coarser-or-equal side, which the restriction allows).
			for (int sd = 0; sd < 4; sd++) {
				const int nx = tx0 + ox[sd], nz = tz0 + oz[sd];
				if (nx < 0 || nz < 0 || nx >= tile_w[d] || nz >= tile_h[d]) {
					continue;
				}
				for (int a = d; a <= tree_depth; a++) {
					const int sh = a - d;
					const uint32_t nid = (uint32_t(a) << 24) | uint32_t((nz >> sh) * tile_w[a] + (nx >> sh));
					const int32_t nk = where_get(nid);
					if (nk >= 0) {
						if (!queued[nk] && !gone[nk]) {
							queued[nk] = 1;
							work.push_back(uint32_t(nk));
						}
						break;
					}
				}
			}
		}
		for (const uint32_t id : drawn) {
			where_set(id, -1);
		}
	}
	tmark(11); // the restriction
	for (uint32_t k = 0; k < drawn.size(); k++) {
		if (gone[k]) {
			continue;
		}
		const uint32_t id = drawn[k];
		const int d = int(id >> 24), ti = int(id & 0xFFFFFF);
		const int e = levels - 1 + d;
		const int x0 = (ti % tile_w[d]) << d, z0 = (ti / tile_w[d]) << d, w = 1 << d;
		// Each side meets one coarser piece or none (the restriction), so its first neighbour tells.
		int mask = 0;
		if (z0 > 0 && _ext_of((z0 - 1) * cw + x0) > e) {
			mask |= 1;
		}
		if (x0 + w < cw && _ext_of(z0 * cw + x0 + w) > e) {
			mask |= 2;
		}
		if (z0 + w < ch && _ext_of((z0 + w) * cw + x0) > e) {
			mask |= 4;
		}
		if (x0 > 0 && _ext_of(z0 * cw + x0 - 1) > e) {
			mask |= 8;
		}
		target_tiles.push_back(id);
		target_tile_masks.push_back(mask);
	}
	tmark(12); // edge masks
}

// Builds the meshes the target lacks on worker threads; with p_wait, waits and shows the target.
void Landscape3D::_launch_meshes(bool p_wait) {
	HashSet<uint64_t> queued;
	// A mesh kept from an earlier visit is wanted from here on: _evict() may come round before the jobs are done and the
	// whole target shows, and _apply_target() then built it again on the main thread (1.2 s in one frame on the way back
	// to a place left half a minute before).
	const auto kept = [&](uint64_t p_key) {
		MeshEntry *e = meshes.getptr(p_key);
		if (e) {
			e->last_used = frame;
		}
		return e != nullptr;
	};
	mesh_jobs.clear();
	// For the jobs' recess reads (_recessed); the jobs before these are done (mesh_jobs is clear).
	recess_on = WorldContracts::ground()->has_recess();
	recess_xform = is_inside_tree() ? get_global_transform() : Transform3D();
	for (uint32_t t = 0; t < target_tiles.size(); t++) {
		const uint32_t id = target_tiles[t];
		const int bk = int(id >> 28), d = int((id >> 24) & 15), ti = int(id & 0xFFFFFF);
		const uint64_t key = _draw_key(id, target_tile_masks[t]);
		if (kept(key) || queued.has(key)) {
			continue;
		}
		queued.insert(key);
		MeshJob job;
		job.key = key;
		job.tile = ti;
		job.depth = d;
		job.k = bk;
		job.mask = target_tile_masks[t];
		if (bk > 0) {
			job.masks.resize(1 << (2 * bk));
			memcpy(job.masks.ptr(), target_batch_masks.ptr() + target_tile_masks[t], job.masks.size());
		}
		mesh_jobs.push_back(job);
	}
	for (int i : drawn_chunks) {
		if (uint32_t(i) < batched_flag.size() && batched_flag[i]) {
			continue;
		}
		const uint64_t key = _mesh_key(i, target_lod[i], target_mask[i]);
		if (kept(key) || queued.has(key)) {
			continue;
		}
		queued.insert(key);
		MeshJob job;
		job.key = key;
		job.chunk = int(i);
		job.level = target_lod[i];
		job.mask = target_mask[i];
		mesh_jobs.push_back(job);
	}
	if (mesh_jobs.is_empty()) {
		_apply_target();
		return;
	}
	mesh_group = WorkerThreadPool::get_singleton()->add_template_group_task(this, &Landscape3D::_mesh_task, (void *)nullptr, int(mesh_jobs.size()), -1, p_wait, SNAME("Landscape3D meshes"));
	if (p_wait) {
		_finish_meshes(true);
	}
}

// Hands the built meshes to the renderer and shows the whole target at once, so no frame has a level next to one
// it does not fit.
void Landscape3D::_finish_meshes(bool p_wait) {
	if (mesh_group < 0) {
		return;
	}
	if (!p_wait && !WorkerThreadPool::get_singleton()->is_group_task_completed(mesh_group)) {
		return;
	}
	WorkerThreadPool::get_singleton()->wait_for_group_task_completion(mesh_group);
	mesh_group = -1;
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	RS *rs = RS::get_singleton();
	for (MeshJob &job : mesh_jobs) {
		MeshEntry entry;
		_add_mesh_entry(entry, job);
		entry.last_used = frame;
		meshes.insert(job.key, entry);
		mesh_builds++;
	}
	mesh_jobs.clear();
	_apply_target();
	last_apply_usec = double(OS::get_singleton()->get_ticks_usec() - t0);
}

// Stops a mesh batch without waiting for all of it: jobs not started return at once, cliff builds under way stop at
// their next check. What was built is kept (its keys carry the ground's generation, so a mesh of the old ground is
// simply not picked again); nothing is shown from the batch, and the next pick asks for what is missing.
void Landscape3D::_cancel_meshes() {
	if (mesh_group < 0) {
		return;
	}
	mesh_cancel.store(true);
	WorkerThreadPool::get_singleton()->wait_for_group_task_completion(mesh_group);
	mesh_cancel.store(false);
	mesh_group = -1;
	RS *rs = RS::get_singleton();
	for (MeshJob &job : mesh_jobs) {
		if (!job.built || meshes.has(job.key)) {
			continue;
		}
		MeshEntry entry;
		_add_mesh_entry(entry, job);
		entry.last_used = frame;
		meshes.insert(job.key, entry);
		mesh_builds++;
	}
	mesh_jobs.clear();
	lods_dirty = true;
}

void Landscape3D::_queue_refresh(const Rect2 &p_area) {
	const bool queued = refresh_pending.has_area();
	refresh_pending = queued ? refresh_pending.merge(p_area) : p_area;
	if (!queued) {
		callable_mp(this, &Landscape3D::_refresh_area).call_deferred();
	}
}

// The source's touch-ups changed the ground in refresh_pending (global x, z): the chunks there read it again, as a
// Landscape edit layer merges only the components a stroke touched; the rest of the landscape stays as built.
void Landscape3D::_refresh_area() {
	const Rect2 area = refresh_pending;
	refresh_pending = Rect2();
	if (!area.has_area() || chunks.is_empty() || rebuild_pending || !is_inside_tree()) {
		return;
	}
	_cancel_tiles(); // they read the 4 m grid this changes
	// The pages over the touched ground bake again. The margin covers what the blend reads around a point: the
	// relief's own reach (cliff and bank relief) and the layers' neighbourhood filters.
	if (virtual_texture.is_valid()) {
		virtual_texture->invalidate(area.grow(8.0 + MAX(cliff_relief, bank_relief)));
	}
	TerrainGenerator3D *gen = Object::cast_to<TerrainGenerator3D>(source.is_empty() ? nullptr : get_node_or_null(source));
	if (!gen || !gen->has_result()) {
		rebuild();
		return;
	}
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	_cancel_meshes();
	_finish_heights(true);
	last_refresh_wait_msec = double(OS::get_singleton()->get_ticks_usec() - t0) / 1000.0;
	const uint64_t relief_before = _relief_gens();
	const Transform3D inv = get_global_transform().affine_inverse();
	Vector2 lo(1e30f, 1e30f), hi(-1e30f, -1e30f);
	for (int k = 0; k < 4; k++) {
		const Vector3 c = inv.xform(Vector3((k & 1) ? area.get_end().x : area.position.x, 0, (k & 2) ? area.get_end().y : area.position.y));
		lo = lo.min(Vector2(c.x, c.z));
		hi = hi.max(Vector2(c.x, c.z));
	}
	const real_t size = chunk_quads * spacing;
	const int x0 = CLAMP(int(Math::floor((lo.x - origin.x) / size)) - 1, 0, cw - 1), x1 = CLAMP(int(Math::floor((hi.x - origin.x) / size)) + 1, 0, cw - 1);
	const int z0 = CLAMP(int(Math::floor((lo.y - origin.y) / size)) - 1, 0, ch - 1), z1 = CLAMP(int(Math::floor((hi.y - origin.y) / size)) + 1, 0, ch - 1);
	const bool streaming = _stream_generator() != nullptr;
	auto ground = [&](int p_x, int p_z) {
		const float h = gen->get_height(Vector3(origin.x + MIN(p_x, vw - 1) * spacing, 0.0, origin.y + MIN(p_z, vh - 1) * spacing));
		return Math::is_nan(h) ? 0.0f : h;
	};
	page_cache_base = String(); // the world cache holds pages (or unpaged heights) of the old ground
	_bump_height_gen();
	LocalVector<int> reread;
	LocalVector<int> measure; // the chunks to measure again (in parallel)
	const int gx0 = x0 * chunk_quads, gx1 = (x1 + 1) * chunk_quads, gz0 = z0 * chunk_quads, gz1 = (z1 + 1) * chunk_quads;
	if (streaming) {
		// The 4 m points first (what a chunk without its own heights is drawn from, and goes back to).
		{
			RWLockWrite hl(heights_lock);
			const int zs = (gz0 + 3) / 4; // rows on the 4 m points, in parallel (the generator reads from any thread)
			TerrainClimate::parallel_for(gz1 / 4 - zs + 1, [&](int k) {
				const int z = (zs + k) * 4;
				for (int x = (gx0 + 3) & ~3; x <= gx1; x += 4) {
					const float h = ground(x, z);
					if (paged) {
						coarse[size_t(z / 4) * cgw + x / 4] = float(Math::round(double(h) * 256.0)) / 256.0f; // as ls_height_q
					} else {
						heights[size_t(z) * gw + x] = h;
					}
				}
			});
		}
		for (int cz = z0; cz <= z1; cz++) {
			for (int cx = x0; cx <= x1; cx++) {
				const int ci = cz * cw + cx;
				Chunk &c = chunks[ci];
				if (c.fine) {
					reread.push_back(ci); // its own heights, read again below
					continue;
				}
				if (!paged) {
					// Between the 4 m points, bilinear (as _fill_task), over this chunk only: a chunk beside it may
					// hold its full heights.
					for (int z = cz * chunk_quads; z <= (cz + 1) * chunk_quads; z++) {
						const int zz0 = z & ~3, zz1 = MIN(zz0 + 4, gh - 1);
						const float fz = float(z - zz0) * 0.25f;
						for (int x = cx * chunk_quads; x <= (cx + 1) * chunk_quads; x++) {
							if ((x & 3) == 0 && z == zz0) {
								continue;
							}
							const int xx0 = x & ~3, xx1 = MIN(xx0 + 4, gw - 1);
							const float fx = float(x - xx0) * 0.25f;
							const float a = Math::lerp(heights[size_t(zz0) * gw + xx0], heights[size_t(zz0) * gw + xx1], fx);
							const float b = Math::lerp(heights[size_t(zz1) * gw + xx0], heights[size_t(zz1) * gw + xx1], fx);
							heights[size_t(z) * gw + x] = Math::lerp(a, b, fz);
						}
					}
				}
				measure.push_back(ci);
			}
		}
	} else {
		const int zn = MIN(gz1, gh - 1) - gz0 + 1;
		TerrainClimate::parallel_for(zn, [&](int k) {
			const int z = gz0 + k;
			for (int x = gx0; x <= MIN(gx1, gw - 1); x++) {
				heights[size_t(z) * gw + x] = ground(x, z);
			}
		});
		for (int cz = z0; cz <= z1; cz++) {
			for (int cx = x0; cx <= x1; cx++) {
				measure.push_back(cz * cw + cx);
			}
		}
	}
	// The run-time edits back over what was read again (the source's heights), as every read adds them.
	if (has_edits.load()) {
		RWLockWrite hl(heights_lock);
		const int zs = ((gz0 + 3) / 4) * 4, xs = (gx0 + 3) & ~3;
		if (streaming) {
			for (int z = zs; z <= MIN(gz1, gh - 1); z += 4) {
				for (int x = xs; x <= MIN(gx1, gw - 1); x += 4) {
					if (paged) {
						coarse[size_t(z / 4) * cgw + x / 4] += _edit_point(x, z);
					} else {
						heights[size_t(z) * gw + x] += _edit_point(x, z);
					}
				}
			}
			if (!paged) {
				// The chunks drawn between the 4 m points: their other points, interpolated again above (each once:
				// neighbours share their edges).
				const int mw = gx1 - gx0 + 1;
				LocalVector<uint8_t> done;
				done.resize_initialized(size_t(mw) * (gz1 - gz0 + 1));
				for (const int ci : measure) {
					const int cx = ci % cw, cz = ci / cw;
					for (int z = cz * chunk_quads; z <= MIN((cz + 1) * chunk_quads, gh - 1); z++) {
						for (int x = cx * chunk_quads; x <= MIN((cx + 1) * chunk_quads, gw - 1); x++) {
							uint8_t &d = done[size_t(z - gz0) * mw + x - gx0];
							if (d || ((x & 3) == 0 && (z & 3) == 0)) {
								continue;
							}
							d = 1;
							heights[size_t(z) * gw + x] += _edit_point(x, z);
						}
					}
				}
			}
		} else {
			for (int z = gz0; z <= MIN(gz1, gh - 1); z++) {
				for (int x = gx0; x <= MIN(gx1, gw - 1); x++) {
					heights[size_t(z) * gw + x] += _edit_point(x, z);
				}
			}
		}
	}
	TerrainClimate::parallel_for(int(measure.size()), [&](int k) {
		const int ci = measure[k];
		_measure_chunk(ci % cw, ci / cw);
		if (streaming) {
			Chunk &c = chunks[ci];
			memcpy(c.coarse_error, c.error, sizeof(c.error));
			c.coarse_min = c.min_h;
			c.coarse_max = c.max_h;
		}
	});
	for (const int ci : measure) {
		_occ_mark(ci);
	}
	_bump_height_gen();
	// Chunks with their own heights are read again on workers (_launch_heights), drawn as they were until then.
	for (int ci : reread) {
		const Rect2 local(lo, hi - lo);
		Rect2 *had = reread_pending.getptr(ci);
		if (had) {
			*had = had->merge(local);
		} else {
			reread_pending.insert(ci, local);
		}
	}
	for (int cz = z0; cz <= z1; cz++) {
		for (int cx = x0; cx <= x1; cx++) {
			const int ci = cz * cw + cx;
			_refresh_tile_stats(ci);
			_bump_chunk_gen(ci);
			if (chunks[ci].body.is_valid()) {
				_free_collision(ci); // built again on the new ground by _update_collision
			}
		}
	}
	if (hole_source.is_valid()) {
		_refresh_holes(area);
	}
	if (cliff_relief > 0.0 || bank_relief > 0.0) {
		_relief_changed(Rect2(origin.x + x0 * size, origin.y + z0 * size, (x1 - x0 + 1) * size, (z1 - z0 + 1) * size));
	}
	// The relief maps redraw only this area, unless something else changed the ground since they were drawn.
	if (relief_before == (relief_dirty.has_area() ? relief_dirty_gens : relief_gens)) {
		const Rect2 local(lo, hi - lo);
		relief_dirty = relief_dirty.has_area() ? relief_dirty.merge(local) : local;
		relief_dirty_gens = _relief_gens();
	} else {
		relief_dirty = Rect2();
	}
	lods_dirty = true;
	_update_collision();
	update_gizmos();
	last_refresh_msec = double(OS::get_singleton()->get_ticks_usec() - t0) / 1000.0;
	last_refresh_chunks = (x1 - x0 + 1) * (z1 - z0 + 1);
}

/* Streaming heights (docs/ideas/terrain.md, "Landscape3D: streaming and off-thread builds") */

// Unpaged heights in the world cache: floats as computed (the paged pieces are 1/256 m steps, stage "land_heights").
static const char *LS_FULL_STAGE = "land_heights_f";

const TerrainGenerator3D *Landscape3D::_stream_generator() const {
	return stream_source.is_valid() ? Object::cast_to<TerrainGenerator3D>(ObjectDB::get_instance(stream_source)) : nullptr;
}

// One row of the 4 m grid (every 4th point, not paged), past the valid points repeating the last row and column as the full
// read does.
void Landscape3D::_coarse_task(uint32_t p_row, void *p_userdata) {
	const TerrainGenerator3D *gen = static_cast<const TerrainGenerator3D *>(p_userdata);
	// Without on-demand droplet tiles' cut (a 4 m grid cannot show it; reading it would erode the whole world).
	// Chunk sides next to a page read the page's points (_h), so the ground stays watertight.
	TerrainGenerator3D::FarRead far;
	const int z = MIN(int(p_row) * 4, gh - 1);
	const real_t wz = origin.y + MIN(z, vh - 1) * spacing;
	const int n = (gw + 3) / 4;
	LocalVector<float> row;
	row.resize(n);
	String name;
	if (!page_cache_base.is_empty()) {
		name = _page_name(2, int(p_row));
		if (WorldCache::load(LS_FULL_STAGE, name, reinterpret_cast<uint8_t *>(row.ptr()), sizeof(float) * n)) {
			for (int k = 0; k < n; k++) {
				heights[size_t(z) * gw + size_t(k) * 4] = row[k];
			}
			return;
		}
	}
	for (int x = 0, k = 0; x < gw; x += 4, k++) {
		const float h = gen->get_height(Vector3(origin.x + MIN(x, vw - 1) * spacing, 0.0, wz));
		heights[size_t(z) * gw + x] = Math::is_nan(h) ? 0.0f : h;
		row[k] = heights[size_t(z) * gw + x];
	}
	if (!name.is_empty()) {
		WorldCache::store(LS_FULL_STAGE, name, reinterpret_cast<const uint8_t *>(row.ptr()), sizeof(float) * n);
	}
}

// Paged heights: whole 1/256 m steps (at most 2 mm off), so a piece computed and the same piece read back from the
// world cache are the same values, and the 4 m grid and the pages agree on the points they share.
static inline int32_t ls_height_q(float p_h) {
	return Math::is_nan(p_h) ? 0 : int32_t(Math::round(double(p_h) * 256.0));
}

// A piece of heights for the world cache: steps as differences along each row (a row's first from the row above's
// first), which zstd packs to about two bytes a height on smooth ground.
static void ls_pack_heights(const float *p_h, int p_w, int p_hh, LocalVector<int32_t> &r_out) {
	r_out.resize(p_w * p_hh);
	int32_t up = 0;
	for (int j = 0; j < p_hh; j++) {
		int32_t prev = up;
		for (int i = 0; i < p_w; i++) {
			const int32_t q = int32_t(Math::round(double(p_h[j * p_w + i]) * 256.0));
			r_out[j * p_w + i] = q - prev;
			prev = q;
			if (i == 0) {
				up = q;
			}
		}
	}
}

static void ls_unpack_heights(const int32_t *p_in, int p_w, int p_hh, float *r_h) {
	int32_t up = 0;
	for (int j = 0; j < p_hh; j++) {
		int32_t q = up;
		for (int i = 0; i < p_w; i++) {
			q += p_in[j * p_w + i];
			r_h[j * p_w + i] = float(q) / 256.0f;
			if (i == 0) {
				up = q;
			}
		}
	}
}

// The world cache's name for a block of the 4 m grid (p_kind 0) or a chunk's page (1).
String Landscape3D::_page_name(int p_kind, int p_index) const {
	WorldCacheKey key("land_heights");
	const CharString base = page_cache_base.ascii();
	key.bytes(base.get_data(), base.length());
	key.value(int32_t(p_kind));
	key.value(int32_t(p_index));
	return key.finish();
}

// One block of the 4 m grid (paged): from the world cache when it holds it, else sampled and stored.
// One block of the 4 m grid read in full: from the world cache, or (p_compute) from the generator and then stored
// there. Returns false when not computed and not cached, or when stopped (block_cancel).
bool Landscape3D::_read_block(int p_block, const TerrainGenerator3D *p_gen, LocalVector<float> &r_h, bool p_compute) {
	const int bx_n = (cgw + COARSE_BLOCK - 1) / COARSE_BLOCK;
	const int cx0 = (p_block % bx_n) * COARSE_BLOCK, cz0 = (p_block / bx_n) * COARSE_BLOCK;
	const int bw = MIN(COARSE_BLOCK, cgw - cx0), bh = MIN(COARSE_BLOCK, cgh - cz0);
	r_h.resize(bw * bh);
	String name;
	if (!page_cache_base.is_empty()) {
		name = _page_name(0, p_block);
		LocalVector<int32_t> q;
		q.resize(bw * bh);
		if (WorldCache::load("land_heights", name, reinterpret_cast<uint8_t *>(q.ptr()), sizeof(int32_t) * q.size())) {
			ls_unpack_heights(q.ptr(), bw, bh, r_h.ptr());
			return true;
		}
	}
	if (!p_compute) {
		return false;
	}
	TerrainGenerator3D::FarRead far; // as _coarse_task
	for (int j = 0; j < bh; j++) {
		if (block_cancel.load(std::memory_order_relaxed)) {
			return false;
		}
		const real_t wz = origin.y + MIN((cz0 + j) * 4, vh - 1) * spacing;
		for (int i = 0; i < bw; i++) {
			r_h[j * bw + i] = float(ls_height_q(p_gen->get_height(Vector3(origin.x + MIN((cx0 + i) * 4, vw - 1) * spacing, 0.0, wz)))) / 256.0f;
		}
	}
	if (!name.is_empty()) {
		LocalVector<int32_t> q;
		ls_pack_heights(r_h.ptr(), bw, bh, q);
		WorldCache::store("land_heights", name, reinterpret_cast<const uint8_t *>(q.ptr()), sizeof(int32_t) * q.size());
	}
	return true;
}

void Landscape3D::_coarse_block_task(uint32_t p_block, void *p_userdata) {
	struct Done {
		std::atomic<int> &n;
		~Done() { n.fetch_add(1); }
	} done{ blocks_done };
	const TerrainGenerator3D *gen = static_cast<const TerrainGenerator3D *>(p_userdata);
	const int bx_n = (cgw + COARSE_BLOCK - 1) / COARSE_BLOCK;
	const int cx0 = int(p_block % bx_n) * COARSE_BLOCK, cz0 = int(p_block / bx_n) * COARSE_BLOCK;
	const int bw = MIN(COARSE_BLOCK, cgw - cx0), bh = MIN(COARSE_BLOCK, cgh - cz0);
	LocalVector<float> h;
	_read_block(int(p_block), gen, h, true);
	_add_edits(cx0 * 4, cz0 * 4, 4, bw, bh, h.ptr(), bw);
	for (int j = 0; j < bh; j++) {
		memcpy(coarse.ptr() + size_t(cz0 + j) * cgw + cx0, h.ptr() + j * bw, bw * sizeof(float));
	}
	block_exact[p_block] = 1;
}

// rebuild()'s quick look: the cached block, or every ROUGH_STRIDE-th point read and the rest bilinear between them.
void Landscape3D::_rough_block_task(uint32_t p_block, void *p_userdata) {
	struct Done {
		std::atomic<int> &n;
		~Done() { n.fetch_add(1); }
	} done{ blocks_done };
	const TerrainGenerator3D *gen = static_cast<const TerrainGenerator3D *>(p_userdata);
	const int bx_n = (cgw + COARSE_BLOCK - 1) / COARSE_BLOCK;
	const int cx0 = int(p_block % bx_n) * COARSE_BLOCK, cz0 = int(p_block / bx_n) * COARSE_BLOCK;
	const int bw = MIN(COARSE_BLOCK, cgw - cx0), bh = MIN(COARSE_BLOCK, cgh - cz0);
	LocalVector<float> h;
	if (_read_block(int(p_block), gen, h, false)) {
		_add_edits(cx0 * 4, cz0 * 4, 4, bw, bh, h.ptr(), bw);
		for (int j = 0; j < bh; j++) {
			memcpy(coarse.ptr() + size_t(cz0 + j) * cgw + cx0, h.ptr() + j * bw, bw * sizeof(float));
		}
		block_exact[p_block] = 1;
		return;
	}
	// The sampled points: every ROUGH_STRIDE-th and the block's last row and column.
	const int S = ROUGH_STRIDE;
	const int sw = (bw - 1 + S - 1) / S + 1, sh = (bh - 1 + S - 1) / S + 1;
	LocalVector<float> p;
	p.resize(sw * sh);
	TerrainGenerator3D::FarRead far;
	for (int j = 0; j < sh; j++) {
		const int lz = MIN(j * S, bh - 1);
		const real_t wz = origin.y + MIN((cz0 + lz) * 4, vh - 1) * spacing;
		for (int i = 0; i < sw; i++) {
			const int lx = MIN(i * S, bw - 1);
			p[j * sw + i] = float(ls_height_q(gen->get_height(Vector3(origin.x + MIN((cx0 + lx) * 4, vw - 1) * spacing, 0.0, wz)))) / 256.0f;
		}
	}
	for (int lz = 0; lz < bh; lz++) {
		const int j0 = MIN(lz / S, sh - 1), j1 = MIN(j0 + 1, sh - 1);
		const int z0p = MIN(j0 * S, bh - 1), z1p = MIN(j1 * S, bh - 1);
		const float fz = z1p > z0p ? float(lz - z0p) / float(z1p - z0p) : 0.0f;
		float *row = coarse.ptr() + size_t(cz0 + lz) * cgw + cx0;
		for (int lx = 0; lx < bw; lx++) {
			const int i0 = MIN(lx / S, sw - 1), i1 = MIN(i0 + 1, sw - 1);
			const int x0p = MIN(i0 * S, bw - 1), x1p = MIN(i1 * S, bw - 1);
			const float fx = x1p > x0p ? float(lx - x0p) / float(x1p - x0p) : 0.0f;
			const float a = Math::lerp(p[j0 * sw + i0], p[j0 * sw + i1], fx);
			const float b = Math::lerp(p[j1 * sw + i0], p[j1 * sw + i1], fx);
			row[lx] = Math::lerp(a, b, fz);
		}
	}
	_add_edits(cx0 * 4, cz0 * 4, 4, bw, bh, coarse.ptr() + size_t(cz0) * cgw + cx0, cgw);
	block_exact[p_block] = 0;
}

void Landscape3D::_block_task(uint32_t p_index, void *p_userdata) {
	BlockJob &job = block_jobs[p_index];
	if (block_cancel.load(std::memory_order_relaxed)) {
		return;
	}
	job.done = _read_block(job.block, static_cast<const TerrainGenerator3D *>(p_userdata), job.h, true);
	if (job.done) {
		const int bx_n = (cgw + COARSE_BLOCK - 1) / COARSE_BLOCK;
		const int cx0 = (job.block % bx_n) * COARSE_BLOCK, cz0 = (job.block / bx_n) * COARSE_BLOCK;
		_add_edits(cx0 * 4, cz0 * 4, 4, MIN(COARSE_BLOCK, cgw - cx0), MIN(COARSE_BLOCK, cgh - cz0), job.h.ptr(), MIN(COARSE_BLOCK, cgw - cx0));
	}
}

// The next rough blocks to read in full, nearest the camera first.
void Landscape3D::_launch_blocks() {
	if (blocks_rough <= 0 || block_group >= 0 || miss_group >= 0 || !paged) { // the estimate first
		return;
	}
	const TerrainGenerator3D *gen = _stream_generator();
	if (!gen) {
		return;
	}
	const Vector3 eye = (is_inside_tree() ? get_global_transform().affine_inverse() : Transform3D()).xform(last_camera.origin);
	const int bx_n = (cgw + COARSE_BLOCK - 1) / COARSE_BLOCK;
	const real_t bsize = real_t(COARSE_BLOCK * 4) * spacing;
	struct Candidate {
		float d = 0.0f;
		int block = 0;
		bool operator<(const Candidate &p_other) const { return d < p_other.d; }
	};
	LocalVector<Candidate> list;
	for (uint32_t b = 0; b < block_exact.size(); b++) {
		if (block_exact[b]) {
			continue;
		}
		const Vector2 c(origin.x + ((b % bx_n) + 0.5f) * bsize, origin.y + ((b / bx_n) + 0.5f) * bsize);
		list.push_back({ have_camera ? float(c.distance_to(Vector2(eye.x, eye.z))) : float(b), int(b) });
	}
	if (list.is_empty()) {
		blocks_rough = 0;
		return;
	}
	list.sort();
	// While the view reads no heights of its own, all workers but one (left for the meshes, which are low priority, and
	// the other systems) read blocks at normal priority; otherwise one low-priority share.
	const int threads = WorkerThreadPool::get_singleton()->get_thread_count();
	const bool idle = height_group < 0 && reread_pending.is_empty();
	const int batch = MIN(int(list.size()), idle ? MAX(1, threads - 1) : MAX(2, threads));
	block_jobs.resize(batch);
	for (int i = 0; i < batch; i++) {
		block_jobs[i] = BlockJob();
		block_jobs[i].block = list[i].block;
	}
	block_group = WorkerThreadPool::get_singleton()->add_template_group_task(this, &Landscape3D::_block_task, (void *)const_cast<TerrainGenerator3D *>(gen), batch, -1, idle, SNAME("Landscape3D blocks"));
}

// A non-fine chunk's errors from the 4 m grid (as rebuild() sets them): unread below COARSE, the 4 m grid's misses
// added above.
void Landscape3D::_coarse_errors(Chunk &r_chunk) {
	for (int l = 0; l < COARSE; l++) {
		r_chunk.error[l] = UNREAD;
	}
	for (int l = COARSE; l < levels; l++) {
		r_chunk.error[l] += coarse_miss[l];
	}
	for (int l = COARSE + 1; l < levels; l++) {
		r_chunk.error[l] = MAX(r_chunk.error[l], r_chunk.error[l - 1]);
	}
}

// Blocks read in full go into the 4 m grid (between mesh batches, which read it), and the chunks on them that draw
// from it are measured again.
void Landscape3D::_finish_blocks(bool p_wait) {
	if (block_group < 0) {
		return;
	}
	if (!p_wait) {
		if (!WorkerThreadPool::get_singleton()->is_group_task_completed(block_group)) {
			return;
		}
		// Between mesh batches; but where a new batch starts every frame (the editor's view), after a few frames
		// the batch is stopped (its meshes are made again), or the blocks would never come in.
		if (mesh_group >= 0 && ++block_wait_frames < 4) {
			return;
		}
	}
	block_wait_frames = 0;
	_cancel_meshes();
	WorkerThreadPool::get_singleton()->wait_for_group_task_completion(block_group);
	block_group = -1;
	const int bx_n = (cgw + COARSE_BLOCK - 1) / COARSE_BLOCK;
	const uint64_t relief_before = _relief_gens();
	Rect2 relief_area;
	LocalVector<int> remeasure;
	_bump_height_gen();
	for (BlockJob &job : block_jobs) {
		if (!job.done || block_exact[job.block]) {
			continue;
		}
		const int cx0 = (job.block % bx_n) * COARSE_BLOCK, cz0 = (job.block / bx_n) * COARSE_BLOCK;
		const int bw = MIN(COARSE_BLOCK, cgw - cx0), bh = MIN(COARSE_BLOCK, cgh - cz0);
		{
			RWLockWrite hl(heights_lock);
			for (int j = 0; j < bh; j++) {
				memcpy(coarse.ptr() + size_t(cz0 + j) * cgw + cx0, job.h.ptr() + j * bw, bw * sizeof(float));
			}
		}
		block_exact[job.block] = 1;
		blocks_rough--;
		tiles_scan = tiles_pending > 0;
		// The chunks on the block (and those sharing its edge points).
		const int x0 = MAX(0, (cx0 * 4 - 1) / chunk_quads), x1 = MIN(cw - 1, ((cx0 + bw - 1) * 4) / chunk_quads);
		const int z0 = MAX(0, (cz0 * 4 - 1) / chunk_quads), z1 = MIN(ch - 1, ((cz0 + bh - 1) * 4) / chunk_quads);
		for (int cz = z0; cz <= z1; cz++) {
			for (int cx = x0; cx <= x1; cx++) {
				remeasure.push_back(cz * cw + cx);
			}
		}
		const Rect2 br(origin.x + cx0 * 4 * spacing, origin.y + cz0 * 4 * spacing, (bw - 1) * 4 * spacing, (bh - 1) * 4 * spacing);
		const Rect2 ar = br.grow(4.0 * spacing);
		relief_area = relief_area.has_area() ? relief_area.merge(ar) : ar;
		if (cliff_relief > 0.0 || bank_relief > 0.0) {
			_relief_changed(ar);
		}
	}
	block_jobs.clear();
	// Blocks share their edge chunks: each measured once.
	remeasure.sort();
	LocalVector<int> once;
	for (uint32_t k = 0; k < remeasure.size(); k++) {
		if (k == 0 || remeasure[k] != remeasure[k - 1]) {
			once.push_back(remeasure[k]);
		}
	}
	remeasure = once;
	// The chunks drawing from the 4 m grid: errors and bounds again, as rebuild() sets them.
	TerrainClimate::parallel_for(int(remeasure.size()), [&](int k) {
		Chunk &c = chunks[remeasure[k]];
		if (!c.page.is_empty()) {
			return;
		}
		_measure_chunk(remeasure[k] % cw, remeasure[k] / cw);
		_coarse_errors(c);
	});
	for (const int ci : remeasure) {
		_occ_mark(ci);
	}
	for (int ci : remeasure) {
		Chunk &c = chunks[ci];
		if (c.page.is_empty()) {
			memcpy(c.coarse_error, c.error, sizeof(c.error));
			c.coarse_min = c.min_h;
			c.coarse_max = c.max_h;
			_refresh_tile_stats(ci);
		}
		_bump_chunk_gen(ci);
	}
	_bump_height_gen();
	lods_dirty = true;
	if (relief_before == (relief_dirty.has_area() ? relief_dirty_gens : relief_gens) && relief_area.has_area()) {
		relief_dirty = relief_dirty.has_area() ? relief_dirty.merge(relief_area) : relief_area;
		relief_dirty_gens = _relief_gens();
	} else {
		relief_dirty = Rect2();
	}
}

// Stops the block reads (the generator is about to change): their results are dropped, the blocks stay rough.
void Landscape3D::_cancel_blocks() {
	if (block_group < 0) {
		return;
	}
	block_cancel.store(true);
	WorkerThreadPool::get_singleton()->wait_for_group_task_completion(block_group);
	block_cancel.store(false);
	block_group = -1;
	block_jobs.clear();
}

// One sample of the quick look's estimate: the chunk read in full, its errors against those of its 4 m points alone.
void Landscape3D::_miss_task(uint32_t p_index, void *p_userdata) {
	MissJob &job = miss_jobs[p_index];
	if (block_cancel.load(std::memory_order_relaxed)) {
		return;
	}
	LocalVector<float> h;
	_read_page(job.chunk, static_cast<const TerrainGenerator3D *>(p_userdata), h);
	float mn = 0.0f, mx = 0.0f;
	_measure(h.ptr(), chunk_quads + 1, job.full, mn, mx);
	_measure(h.ptr(), chunk_quads + 1, job.coarse, mn, mx, 4);
	job.done = true;
}

// All workers but one (the view's own reads are low priority and keep that one).
void Landscape3D::_launch_miss() {
	if (!miss_pending || miss_group >= 0) {
		return;
	}
	const TerrainGenerator3D *gen = _stream_generator();
	if (!gen) {
		return;
	}
	miss_jobs.resize(miss_samples.size());
	for (uint32_t i = 0; i < miss_samples.size(); i++) {
		miss_jobs[i] = MissJob();
		miss_jobs[i].chunk = miss_samples[i];
	}
	miss_group = WorkerThreadPool::get_singleton()->add_template_group_task(this, &Landscape3D::_miss_task, (void *)const_cast<TerrainGenerator3D *>(gen), int(miss_jobs.size()), MAX(1, WorkerThreadPool::get_singleton()->get_thread_count() - 1), true, SNAME("Landscape3D detail estimate"));
}

// The estimate in: added to the errors of the chunks not read in full (and to what read ones go back to).
void Landscape3D::_finish_miss(bool p_wait) {
	if (miss_group < 0 || (!p_wait && !WorkerThreadPool::get_singleton()->is_group_task_completed(miss_group))) {
		return;
	}
	WorkerThreadPool::get_singleton()->wait_for_group_task_completion(miss_group);
	miss_group = -1;
	float miss[8] = {};
	for (const MissJob &job : miss_jobs) {
		if (!job.done) {
			miss_jobs.clear();
			return; // stopped: launched again
		}
		for (int l = COARSE; l < levels; l++) {
			miss[l] = MAX(miss[l], job.full[l] - job.coarse[l]);
		}
	}
	miss_jobs.clear();
	miss_samples.clear();
	miss_pending = false;
	_apply_miss(miss, true);
}

// Stops the estimate's reads (the generator is about to change); it is launched again.
void Landscape3D::_cancel_miss() {
	if (miss_group < 0) {
		return;
	}
	block_cancel.store(true);
	WorkerThreadPool::get_singleton()->wait_for_group_task_completion(miss_group);
	block_cancel.store(false);
	miss_group = -1;
	miss_jobs.clear();
}

// The 4 m grid's misses per level, with a margin, added to the errors as rebuild() does.
void Landscape3D::_apply_miss(const float *p_miss, bool p_tiles) {
	float miss[8] = {};
	detail_estimate = 0.0f;
	for (int l = COARSE; l < levels; l++) {
		miss[l] = p_miss[l] * 1.25f;
		detail_estimate = MAX(detail_estimate, miss[l]);
	}
	memcpy(coarse_miss, miss, sizeof(coarse_miss));
	TerrainClimate::parallel_for(int(chunks.size()), [&](int i) {
		Chunk &c = chunks[i];
		if (!c.fine) {
			for (int l = COARSE; l < levels; l++) {
				c.error[l] += miss[l];
			}
			for (int l = COARSE + 1; l < levels; l++) {
				c.error[l] = MAX(c.error[l], c.error[l - 1]);
			}
		}
		// What a dropped page goes back to.
		for (int l = COARSE; l < levels; l++) {
			c.coarse_error[l] += miss[l];
		}
		for (int l = COARSE + 1; l < levels; l++) {
			c.coarse_error[l] = MAX(c.coarse_error[l], c.coarse_error[l - 1]);
		}
	});
	if (p_tiles) {
		_aggregate_tiles();
		lods_dirty = true;
	}
}

// One row of the grid between the 4 m points, bilinear from them.
void Landscape3D::_fill_task(uint32_t p_row, void *p_userdata) {
	const int z = int(p_row);
	const int z0 = z & ~3;
	const int z1 = MIN(z0 + 4, gh - 1);
	const float fz = float(z - z0) * 0.25f;
	float *row = heights.ptr() + size_t(z) * gw;
	const float *r0 = heights.ptr() + size_t(z0) * gw;
	const float *r1 = heights.ptr() + size_t(z1) * gw;
	for (int x = 0; x < gw; x++) {
		if ((x & 3) == 0 && z == z0) {
			continue;
		}
		const int x0 = x & ~3;
		const int x1 = MIN(x0 + 4, gw - 1);
		const float fx = float(x - x0) * 0.25f;
		const float a = Math::lerp(r0[x0], r0[x1], fx);
		const float b = Math::lerp(r1[x0], r1[x1], fx);
		row[x] = Math::lerp(a, b, fz);
	}
}

// One chunk in full into its own buffer, then its level errors; the main thread copies it in.
void Landscape3D::_height_task(uint32_t p_index, void *p_userdata) {
	const TerrainGenerator3D *gen = static_cast<const TerrainGenerator3D *>(p_userdata);
	HeightJob &job = height_jobs[p_index];
	_read_page(job.chunk, gen, job.h);
	_stamp_breaklines(job.h.ptr(), chunk_quads + 1, (job.chunk % cw) * chunk_quads, (job.chunk / cw) * chunk_quads, chunk_quads + 1, chunk_quads + 1);
	// The run-time edits over the source's heights (the world cache keeps the source's).
	_add_edits((job.chunk % cw) * chunk_quads, (job.chunk / cw) * chunk_quads, 1, chunk_quads + 1, chunk_quads + 1, job.h.ptr(), chunk_quads + 1);
	_measure(job.h.ptr(), chunk_quads + 1, job.error, job.min_h, job.max_h, 1, &job.steep);
}

// A chunk's heights in full: the page from the world cache when it holds it (paged), else read and (paged) stored.
// Returns true when loaded from the cache.
bool Landscape3D::_read_page(int p_chunk, const TerrainGenerator3D *p_gen, LocalVector<float> &r_h) {
	const int row = chunk_quads + 1;
	const int x0 = (p_chunk % cw) * chunk_quads;
	const int z0 = (p_chunk / cw) * chunk_quads;
	r_h.resize(row * row);
	String name;
	if (!paged && !page_cache_base.is_empty()) {
		name = _page_name(1, p_chunk);
		if (WorldCache::load(LS_FULL_STAGE, name, reinterpret_cast<uint8_t *>(r_h.ptr()), sizeof(float) * r_h.size())) {
			pages_loaded.fetch_add(1, std::memory_order_relaxed);
			return true;
		}
	}
	if (paged && !page_cache_base.is_empty()) {
		name = _page_name(1, p_chunk);
		LocalVector<int32_t> q;
		q.resize(row * row);
		if (WorldCache::load("land_heights", name, reinterpret_cast<uint8_t *>(q.ptr()), sizeof(int32_t) * q.size())) {
			ls_unpack_heights(q.ptr(), row, row, r_h.ptr());
			pages_loaded.fetch_add(1, std::memory_order_relaxed);
			return true;
		}
	}
	// As the generator's own grids: at twice the on-demand droplet tiles' spacing or coarser, without their cut.
	const int far = p_gen->is_tile_erosion_lazy() && spacing >= 2.0 * p_gen->get_tile_erosion_spacing() ? 1 : 0;
	TerrainGenerator3D::far_reads += far;
	for (int j = 0; j < row; j++) {
		const real_t wz = origin.y + MIN(z0 + j, vh - 1) * spacing;
		for (int i = 0; i < row; i++) {
			const float h = p_gen->get_height(Vector3(origin.x + MIN(x0 + i, vw - 1) * spacing, 0.0, wz));
			r_h[j * row + i] = paged ? float(ls_height_q(h)) / 256.0f : (Math::is_nan(h) ? 0.0f : h);
		}
	}
	TerrainGenerator3D::far_reads -= far;
	if (!paged && !name.is_empty()) {
		WorldCache::store(LS_FULL_STAGE, name, reinterpret_cast<const uint8_t *>(r_h.ptr()), sizeof(float) * r_h.size());
	}
	if (paged) {
		pages_computed.fetch_add(1, std::memory_order_relaxed);
		if (!name.is_empty()) {
			LocalVector<int32_t> q;
			ls_pack_heights(r_h.ptr(), row, row, q);
			WorldCache::store("land_heights", name, reinterpret_cast<const uint8_t *>(q.ptr()), sizeof(int32_t) * q.size());
		}
	}
	return false;
}

void Landscape3D::_start_heights(const LocalVector<int> &p_chunks, bool p_wait) {
	const TerrainGenerator3D *gen = _stream_generator();
	if (!gen || p_chunks.is_empty() || height_group >= 0) {
		return;
	}
	height_jobs.resize(p_chunks.size());
	for (uint32_t i = 0; i < p_chunks.size(); i++) {
		height_jobs[i].chunk = p_chunks[i];
		chunks[p_chunks[i]].loading = true;
	}
	height_group = WorkerThreadPool::get_singleton()->add_template_group_task(this, &Landscape3D::_height_task, (void *)const_cast<TerrainGenerator3D *>(gen), int(height_jobs.size()), -1, p_wait, SNAME("Landscape3D heights"));
}

// The next chunks to read: those the view needs first, then the rest, nearest the camera first.
void Landscape3D::_launch_heights() {
	if (height_group >= 0 || !_stream_generator()) {
		return;
	}
	if (!reread_pending.is_empty()) {
		LocalVector<int> pick;
		for (const KeyValue<int, Rect2> &kv : reread_pending) {
			if (!chunks[kv.key].loading) {
				pick.push_back(kv.key);
			}
		}
		_start_heights(pick, false);
		if (height_group >= 0) {
			return;
		}
	}
	if (coarse_chunks <= 0) {
		return;
	}
	const Vector3 eye = (is_inside_tree() ? get_global_transform().affine_inverse() : Transform3D()).xform(last_camera.origin);
	const real_t size = chunk_quads * spacing;
	struct Candidate {
		float order = 0.0f;
		int chunk = 0;
		bool operator<(const Candidate &p_other) const { return order < p_other.order; }
	};
	LocalVector<Candidate> list;
	// Paged: chunks the view does not need are read ahead, nearest first, only while the pool is under 90% full.
	const bool room = !paged || double(pages) * sizeof(float) * (chunk_quads + 1) * (chunk_quads + 1) < height_pool_mb * 1024.0 * 1024.0 * 0.9;
	// Paged: only what the view needs, and while the pool has room the chunks drawn alone one step from needing
	// their page (at the 4 m grid's own level: a closer camera would refine them); not paged: every chunk, nearest
	// and most needed first. Chunks drawn coarser gain nothing from a page, and reading them all kept the reads and
	// mesh builds going on every frame of a wide view.
	LocalVector<int> scan;
	if (paged) {
		for (int i : need_list) {
			scan.push_back(i);
		}
		if (room) {
			for (int i : drawn_chunks) {
				if ((uint32_t(i) >= need.size() || need[i] < 2) && uint32_t(i) < raw_l.size() && raw_l[i] <= COARSE) {
					scan.push_back(i);
				}
			}
		}
	}
	const uint32_t scan_n = paged ? scan.size() : chunks.size();
	for (uint32_t si = 0; si < scan_n; si++) {
		const uint32_t i = paged ? uint32_t(scan[si]) : si;
		const Chunk &c = chunks[i];
		if (c.fine || c.loading) {
			continue;
		}
		const Vector2 centre(origin.x + ((i % cw) + 0.5f) * size, origin.y + ((i / cw) + 0.5f) * size);
		Candidate cand;
		cand.chunk = int(i);
		cand.order = (have_camera ? centre.distance_to(Vector2(eye.x, eye.z)) : float(i)) + (i < need.size() ? float(3 - MIN(int(need[i]), 3)) * 1e9f : 3e9f);
		list.push_back(cand);
	}
	if (list.is_empty()) {
		return;
	}
	// Ground the collision target will stand on comes first of all.
	if (Node3D *tn = collision_enabled ? _collision_node() : nullptr) {
		const Vector3 t = get_global_transform().affine_inverse().xform(tn->get_global_position());
		for (Candidate &cand : list) {
			const int cx = cand.chunk % cw, cz = cand.chunk / cw;
			const Rect2 r(origin.x + cx * size, origin.y + cz * size, size, size);
			const Vector2 q(CLAMP(real_t(t.x), r.position.x, r.position.x + size), CLAMP(real_t(t.z), r.position.y, r.position.y + size));
			if (q.distance_to(Vector2(t.x, t.z)) <= collision_radius) {
				cand.order -= 4e9f;
			}
		}
	}
	list.sort();
	const int batch = MIN(int(list.size()), MAX(4, WorkerThreadPool::get_singleton()->get_thread_count() * 2));
	LocalVector<int> pick;
	for (int i = 0; i < batch; i++) {
		pick.push_back(list[i].chunk);
	}
	_start_heights(pick, false);
}

// Copies read chunks into the grid. Waits for any mesh batch first: those read the grid.
void Landscape3D::_finish_heights(bool p_wait) {
	if (height_group < 0) {
		return;
	}
	if (!p_wait && (mesh_group >= 0 || !WorkerThreadPool::get_singleton()->is_group_task_completed(height_group))) {
		return;
	}
	_finish_meshes(true);
	WorkerThreadPool::get_singleton()->wait_for_group_task_completion(height_group);
	height_group = -1;
	const int row = chunk_quads + 1;
	const uint64_t relief_before = _relief_gens();
	Rect2 relief_area;
	_bump_height_gen(); // before and after the copies: a normal worked out from a mix of the two is never kept
	for (HeightJob &job : height_jobs) {
		Chunk &c = chunks[job.chunk];
		const int cx = job.chunk % cw;
		const int cz = job.chunk / cw;
		float height_moved = 1e9f; // paged: the page replaces coarse points kept elsewhere, taken as any change
		if (paged) {
			RWLockWrite hl(heights_lock);
			if (c.page.is_empty()) {
				pages++;
				page_set.insert(job.chunk);
			}
			c.page = std::move(job.h);
			c.page_used = frame;
		} else {
			// How far the heights moved (the interpolated coarse points to the read ones, or a touch-up): pages
			// coarser than that see no change and are not baked again (_set_chunk_mesh).
			float moved = 0.0f;
			RWLockWrite hl(heights_lock); // the ground pages' walk may be reading (_vt_fine_range)
			for (int j = 0; j < row; j++) {
				float *dst = heights.ptr() + size_t(cz * chunk_quads + j) * gw + cx * chunk_quads;
				const float *src = job.h.ptr() + j * row;
				for (int i = 0; i < row; i++) {
					moved = MAX(moved, Math::abs(dst[i] - src[i]));
				}
				memcpy(dst, src, row * sizeof(float));
			}
			height_moved = moved;
		}
		memcpy(c.error, job.error, sizeof(c.error));
		c.min_h = job.min_h;
		c.max_h = job.max_h;
		c.steep = job.steep;
		_occ_mark(job.chunk);
		_refresh_tile_stats(job.chunk);
		c.loading = false;
		Rect2 changed; // a chunk read again after a touch-up changed only there; one read for the first time, all of it
		if (const Rect2 *ra = reread_pending.getptr(job.chunk)) {
			changed = *ra;
			reread_pending.erase(job.chunk);
		}
		if (!c.fine) {
			c.fine = true;
			coarse_chunks--;
			chunks_streamed++;
		}
		// Its own vertices and the normals along its neighbours' sides (and corners) change.
		for (int dz = -1; dz <= 1; dz++) {
			for (int dx = -1; dx <= 1; dx++) {
				if (cx + dx >= 0 && cx + dx < cw && cz + dz >= 0 && cz + dz < ch) {
					_bump_chunk_gen((cz + dz) * cw + cx + dx, height_moved);
				}
			}
		}
		// The relief follows the full-resolution normals: placers on it lay that ground again.
		{
			const real_t size = chunk_quads * spacing;
			const Rect2 cr = Rect2(origin.x + cx * size, origin.y + cz * size, size, size).grow(spacing);
			const Rect2 ar = changed.has_area() ? changed.intersection(cr).grow(spacing) : cr;
			relief_area = relief_area.has_area() ? relief_area.merge(ar) : ar;
			if (cliff_relief > 0.0 || bank_relief > 0.0) {
				_relief_changed(cr);
			}
		}
		if (uint32_t(job.chunk) < need.size()) {
			need[job.chunk] = 0;
		}
	}
	_bump_height_gen();
	height_jobs.clear();
	lods_dirty = true;
	// The relief maps redraw only these chunks' ground (as after a touch-up), unless more changed since they were drawn.
	if (relief_before == (relief_dirty.has_area() ? relief_dirty_gens : relief_gens) && relief_area.has_area()) {
		relief_dirty = relief_dirty.has_area() ? relief_dirty.merge(relief_area) : relief_area;
		relief_dirty_gens = _relief_gens();
	} else {
		relief_dirty = Rect2();
	}
	_drop_pages();
}

// Over the pool: drop the pages needed longest ago (never one drawn finer than the 4 m grid, under collision or
// with holes); those chunks go back to the 4 m grid until needed again.
void Landscape3D::_drop_pages() {
	if (!paged) {
		return;
	}
	const int64_t limit = MAX(int64_t(16), int64_t(height_pool_mb * 1024.0 * 1024.0) / int64_t(sizeof(float) * (chunk_quads + 1) * (chunk_quads + 1)));
	if (pages <= limit) {
		return;
	}
	struct Old {
		uint64_t used = 0;
		int chunk = 0;
		bool operator<(const Old &p_other) const { return used < p_other.used; }
	};
	LocalVector<Old> list;
	for (const int &pi : page_set) {
		const uint32_t i = uint32_t(pi);
		const Chunk &c = chunks[i];
		if (c.page.is_empty() || c.loading || c.body.is_valid() || chunk_holes.has(int(i)) || (i < target_lod.size() && target_lod[i] < COARSE) || (i < need.size() && need[i] >= 2)) {
			continue;
		}
		// Not where its 4 m estimate would have the view read it straight back.
		if (i < last_scale.size() && c.coarse_error[COARSE] * last_scale[i] > lod_error_now * 0.7) {
			continue;
		}
		list.push_back({ c.page_used, int(i) });
	}
	list.sort();
	_finish_meshes(true);
	_bump_height_gen();
	for (uint32_t k = 0; k < list.size() && pages > limit; k++) {
		_drop_page(list[k].chunk);
	}
	_bump_height_gen();
	lods_dirty = true;
}

void Landscape3D::_drop_page(int p_chunk) {
	Chunk &c = chunks[p_chunk];
	{
		RWLockWrite hl(heights_lock);
		c.page.reset();
	}
	pages--;
	pages_dropped++;
	page_set.erase(p_chunk);
	reread_pending.erase(p_chunk); // back on the 4 m grid, which is current
	c.fine = false;
	coarse_chunks++;
	memcpy(c.error, c.coarse_error, sizeof(c.error));
	c.min_h = c.coarse_min;
	c.max_h = c.coarse_max;
	_occ_mark(p_chunk);
	_refresh_tile_stats(p_chunk);
	if (uint32_t(p_chunk) < need.size()) {
		need[p_chunk] = 1;
	}
	const int cx = p_chunk % cw, cz = p_chunk / cw;
	for (int dz = -1; dz <= 1; dz++) {
		for (int dx = -1; dx <= 1; dx++) {
			if (cx + dx >= 0 && cx + dx < cw && cz + dz >= 0 && cz + dz < ch) {
				_bump_chunk_gen((cz + dz) * cw + cx + dx);
			}
		}
	}
	if (cliff_relief > 0.0 || bank_relief > 0.0) {
		const real_t size = chunk_quads * spacing;
		_relief_changed(Rect2(origin.x + cx * size, origin.y + cz * size, size, size).grow(spacing));
	}
}

void Landscape3D::_read_chunks(const LocalVector<int> &p_chunks) {
	_finish_heights(true);
	_start_heights(p_chunks, true);
	_finish_heights(true);
}

void Landscape3D::_wait_all() {
	if (virtual_texture.is_valid()) {
		virtual_texture->walk_finish(); // reads the heights
	}
	_cancel_blocks();
	_cancel_miss();
	_cancel_tiles();
	if (mesh_group >= 0) {
		// The batch is dropped: its jobs stop at their next check (_cancel_meshes).
		mesh_cancel.store(true);
		WorkerThreadPool::get_singleton()->wait_for_group_task_completion(mesh_group);
		mesh_cancel.store(false);
		mesh_group = -1;
		mesh_jobs.clear();
		lods_dirty = true;
	}
	if (height_group >= 0) {
		WorkerThreadPool::get_singleton()->wait_for_group_task_completion(height_group);
		height_group = -1;
		for (HeightJob &job : height_jobs) {
			chunks[job.chunk].loading = false;
		}
		height_jobs.clear();
	}
}

// The generator is about to replace its result (or leave the tree): finish reading it and stop. Unread chunks
// keep their 4 m heights until the next rebuild().
void Landscape3D::_on_source_changing() {
	TerrainGenerator3D *src = Object::cast_to<TerrainGenerator3D>(ObjectDB::get_instance(stream_source));
	if (src && src->is_touching_up()) {
		// Touch-ups change the ground in place (same size and grids): only the reads of it stop. Meshes read this
		// landscape's own heights, so their batch is dropped rather than waited for. Block reads stop (they read it).
		_cancel_meshes();
		_cancel_blocks();
		_cancel_miss();
		_cancel_tiles();
		if (height_group >= 0) {
			WorkerThreadPool::get_singleton()->wait_for_group_task_completion(height_group);
			height_group = -1;
			for (HeightJob &job : height_jobs) {
				chunks[job.chunk].loading = false;
			}
			height_jobs.clear();
		}
		return;
	}
	_wait_all();
	TerrainGenerator3D *gen = Object::cast_to<TerrainGenerator3D>(ObjectDB::get_instance(stream_source));
	if (gen) {
		const Callable cb = callable_mp(this, &Landscape3D::_on_source_changing);
		if (gen->is_connected(SNAME("changing"), cb)) {
			gen->disconnect(SNAME("changing"), cb);
		}
		if (gen->is_connected(SceneStringName(tree_exiting), cb)) {
			gen->disconnect(SceneStringName(tree_exiting), cb);
		}
	}
	stream_source = ObjectID();
}

void Landscape3D::load_all_heights() {
	if (!_stream_generator()) {
		return;
	}
	LocalVector<int> all;
	for (uint32_t i = 0; i < chunks.size(); i++) {
		if (!chunks[i].fine) {
			all.push_back(int(i));
		}
	}
	if (all.is_empty()) {
		return;
	}
	_read_chunks(all);
	if (have_camera) {
		update_lods(last_camera, last_projection, last_viewport_height);
	}
}

/* Levels */

// Synchronous: reads the chunks this view needs in full first (so the frame is exact), builds the missing meshes on
// worker threads and waits for them. The node itself does the same each frame without waiting.
void Landscape3D::update_lods(const Transform3D &p_camera, const Projection &p_projection, real_t p_viewport_height) {
	_update_lods(p_camera, p_projection, p_viewport_height, 2);
}

void Landscape3D::_update_lods(const Transform3D &p_camera, const Projection &p_projection, real_t p_viewport_height, int p_read) {
	if (chunks.is_empty()) {
		return;
	}
	_finish_meshes(true);
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	_pick_lods(p_camera, p_projection, p_viewport_height);
	for (int pass = 0; pass < 4 && coarse_chunks > 0 && _stream_generator(); pass++) {
		LocalVector<int> needed;
		for (int i : need_list) {
			if (need[i] >= p_read) {
				needed.push_back(i);
			}
		}
		if (needed.is_empty()) {
			break;
		}
		_read_chunks(needed);
		_pick_lods(p_camera, p_projection, p_viewport_height);
	}
	last_update_usec = double(OS::get_singleton()->get_ticks_usec() - t0);
	last_camera = p_camera;
	last_projection = p_projection;
	last_viewport_height = p_viewport_height;
	have_camera = true;
	lods_dirty = false;
	_launch_meshes(true);
}

void Landscape3D::update_lods_from_camera() {
	Camera3D *cam = _camera();
	if (!cam || !cam->get_viewport()) {
		return;
	}
	update_lods(cam->get_global_transform(), cam->get_camera_projection(), cam->get_viewport()->get_visible_rect().size.y);
}

void Landscape3D::set_chunk_quads(int p_quads) {
	int q = 8;
	while (q < p_quads && q < 256) {
		q *= 2;
	}
	chunk_quads = q;
}

void Landscape3D::set_lod_tree(bool p_enable) {
	if (lod_tree == p_enable) {
		return;
	}
	lod_tree = p_enable;
	_finish_meshes(true);
	_build_tiles();
	target_tiles.clear();
	target_tile_masks.clear();
	lods_dirty = true;
}

void Landscape3D::set_batch_quads(int p_quads) {
	batch_quads = CLAMP(p_quads, 0, 256);
	lods_dirty = true;
}

void Landscape3D::set_lod_error(real_t p_pixels) {
	lod_error = MAX(p_pixels, real_t(0.05));
	lods_dirty = true;
}

void Landscape3D::set_cliff_relief(real_t p_metres) {
	if (Math::is_equal_approx(cliff_relief, MAX(p_metres, real_t(0.0)))) {
		return;
	}
	cliff_relief = MAX(p_metres, real_t(0.0));
	// New meshes for every chunk (the cache keys carry the height generation).
	for (uint32_t i = 0; i < chunks.size(); i++) {
		_bump_chunk_gen(i);
	}
	lods_dirty = true;
	_relief_changed(Rect2());
}

void Landscape3D::set_bank_relief(real_t p_metres) {
	if (Math::is_equal_approx(bank_relief, MAX(p_metres, real_t(0.0)))) {
		return;
	}
	bank_relief = MAX(p_metres, real_t(0.0));
	for (uint32_t i = 0; i < chunks.size(); i++) {
		_bump_chunk_gen(i);
	}
	lods_dirty = true;
	_relief_changed(Rect2());
}

void Landscape3D::set_terracette_relief(real_t p_share) {
	p_share = CLAMP(p_share, real_t(0.0), real_t(1.0));
	if (Math::is_equal_approx(terracette_relief, p_share)) {
		return;
	}
	terracette_relief = p_share;
	_publish_cliff_relief(!is_inside_tree());
	_relief_changed(Rect2());
}

// The relief over a rect (landscape space; empty: all of it) changed: WorldGround.relief_changed in world space.
void Landscape3D::_relief_changed(const Rect2 &p_area) {
	if (!is_inside_tree() || !_has_heights()) {
		return;
	}
	Rect2 r = p_area.has_area() ? p_area : Rect2(origin, Vector2((gw - 1) * spacing, (gh - 1) * spacing));
	const Vector3 o = get_global_transform().origin;
	r.position += Vector2(o.x, o.z);
	WorldContracts::ground()->notify_relief_changed(r);
}

void Landscape3D::set_material(const Ref<Material> &p_material) {
	material = p_material;
	_apply_material();
	if (is_inside_tree() && auto_rebuild && !source.is_empty()) {
		_auto_material(get_node_or_null(source)); // a material swapped in after the build reads the generator too
	}
}

void Landscape3D::set_cast_shadows(bool p_enable) {
	cast_shadows = p_enable;
	_apply_material();
}

void Landscape3D::clear() {
	_on_source_changing();
	_free_occluder();
	chunk_holes.clear();
	if (TerrainGenerator3D *hg = Object::cast_to<TerrainGenerator3D>(ObjectDB::get_instance(hole_source))) {
		const Callable hcb = callable_mp(this, &Landscape3D::_on_holes_changed);
		if (hg->is_connected(SNAME("holes_changed"), hcb)) {
			hg->disconnect(SNAME("holes_changed"), hcb);
		}
	}
	hole_source = ObjectID();
	_free_instances();
	_free_all_collision();
	_evict(true);
	chunks.clear();
	{
		RWLockWrite hl(heights_lock);
		heights.clear();
		coarse.clear();
		cgw = cgh = 0;
		paged = false;
		pages = 0;
		gw = gh = 0;
		_bump_height_gen();
	}
	_clear_relief_map(); // The next ground may have the same key: nothing of these is carried over to it.
	_clear_cliff_map();
	need.clear();
	target_lod.clear();
	target_mask.clear();
	target_tiles.clear();
	target_tile_masks.clear();
	target_batch_masks.clear();
	batched_flag.clear();
	batched_list.clear();
	drawn_chunks.clear();
	prev_drawn_chunks.clear();
	drawn_flag.clear();
	touched.clear();
	touched_flag.clear();
	raw_l.clear();
	need_list.clear();
	_pt_clear();
	page_set.clear();
	reread_pending.clear();
	block_exact.clear();
	blocks_rough = 0;
	miss_samples.clear();
	miss_pending = false;
	tiles_pending = 0;
	tiles_scan = false;
	last_scale.clear();
	for (int d = 0; d <= MAX_TREE_DEPTH; d++) {
		tiles[d].clear();
		tile_w[d] = tile_h[d] = 0;
	}
	tree_depth = 0;
	for (int l = 0; l < 8; l++) {
		for (int m = 0; m < 16; m++) {
			indices[l][m].clear();
		}
		measure_taps[l][0].clear();
		measure_taps[l][1].clear();
	}
	gw = gh = vw = vh = cw = ch = 0;
	coarse_chunks = 0;
	detail_estimate = 0.0f;
	have_camera = false;
	lods_dirty = true;
}

/* Holes */

// A triangle is in a hole when the quad holding its centroid is (each triangle of a level's 2x2 fan lies in one
// quad of that level): the hole follows its box to within half a quad, not a whole quad around every hole sample.
bool Landscape3D::_hole_tri(const LocalVector<uint8_t> *p_holes, int p_level, int p_a, int p_b, int p_c) const {
	// Holes are cut at level 0 only (a hole's chunk is pinned there once its heights are read): a coarse triangle
	// spans many quads, and dropping it for its centre quad opened the ground far past the hole.
	if (p_level > 0) {
		return false;
	}
	const int s = 1 << p_level;
	const int rl = (chunk_quads >> p_level) + 1;
	const real_t x = real_t((p_a % rl) + (p_b % rl) + (p_c % rl)) * s / 3.0f;
	const real_t z = real_t((p_a / rl) + (p_b / rl) + (p_c / rl)) * s / 3.0f;
	const int qx = CLAMP(int(x), 0, chunk_quads - 1), qz = CLAMP(int(z), 0, chunk_quads - 1);
	return (*p_holes)[qz * chunk_quads + qx] != 0;
}

int Landscape3D::get_hole_quad_count() const {
	int n = 0;
	for (const KeyValue<int, LocalVector<uint8_t>> &kv : chunk_holes) {
		for (uint8_t f : kv.value) {
			n += f;
		}
	}
	return n;
}

// The cliff kit's recess changed within a world box: new meshes for the chunks it touches (their generation). Not
// relief_changed: the kit fits to the unrecessed face, so it has nothing to refit, and its fit would come back here.
void Landscape3D::_on_recess_changed(const AABB &p_box) {
	if (chunks.is_empty() || !is_inside_tree()) {
		return;
	}
	const AABB b = get_global_transform().affine_inverse().xform(p_box).grow(spacing);
	const real_t size = chunk_quads * spacing;
	for (uint32_t i = 0; i < chunks.size(); i++) {
		const int cx = int(i) % cw, cz = int(i) / cw;
		const Rect2 r(origin.x + cx * size, origin.y + cz * size, size, size);
		if (r.intersects(Rect2(b.position.x, b.position.z, b.size.x, b.size.z), true)) {
			_bump_chunk_gen(i);
		}
	}
	lods_dirty = true;
}

void Landscape3D::_on_holes_changed(const Rect2 &p_rect) {
	_refresh_holes(p_rect);
}

// Reads the source's holes over the chunks touching p_rect (global x, z); a chunk whose holes changed gets new
// meshes (its key changes) and its collision tile again.
void Landscape3D::_refresh_holes(const Rect2 &p_rect) {
	const TerrainGenerator3D *gen = Object::cast_to<TerrainGenerator3D>(ObjectDB::get_instance(hole_source));
	if (!gen || chunks.is_empty()) {
		return;
	}
	_wait_all(); // mesh jobs read the flags
	const Transform3D gt = is_inside_tree() ? get_global_transform() : Transform3D();
	const Transform3D inv = gt.affine_inverse();
	Vector2 lo(1e30f, 1e30f), hi(-1e30f, -1e30f);
	for (int k = 0; k < 4; k++) {
		const Vector3 c = inv.xform(Vector3((k & 1) ? p_rect.get_end().x : p_rect.position.x, 0, (k & 2) ? p_rect.get_end().y : p_rect.position.y));
		lo = lo.min(Vector2(c.x, c.z));
		hi = hi.max(Vector2(c.x, c.z));
	}
	const real_t size = chunk_quads * spacing;
	const int x0 = CLAMP(int(Math::floor((lo.x - origin.x) / size)) - 1, 0, cw - 1), x1 = CLAMP(int(Math::floor((hi.x - origin.x) / size)) + 1, 0, cw - 1);
	const int z0 = CLAMP(int(Math::floor((lo.y - origin.y) / size)) - 1, 0, ch - 1), z1 = CLAMP(int(Math::floor((hi.y - origin.y) / size)) + 1, 0, ch - 1);
	for (int cz = z0; cz <= z1; cz++) {
		for (int cx = x0; cx <= x1; cx++) {
			const int ci = cz * cw + cx;
			LocalVector<uint8_t> f;
			bool any = false;
			Vector2 wlo(1e30f, 1e30f), whi(-1e30f, -1e30f);
			for (int k = 0; k < 4; k++) {
				const Vector3 c = gt.xform(Vector3(origin.x + (cx + (k & 1)) * size, 0, origin.y + (cz + ((k >> 1) & 1)) * size));
				wlo = wlo.min(Vector2(c.x, c.z));
				whi = whi.max(Vector2(c.x, c.z));
			}
			if (gen->has_holes_in(Rect2(wlo, whi - wlo).grow(spacing))) {
				// One flag per quad: a hole where the ground across the quad (from its lowest corner to its highest, at
				// its centre) passes through a hole box. On a steep wall the centre's height alone can lie above or
				// below a passage the wall crosses.
				f.resize(chunk_quads * chunk_quads);
				for (int j = 0; j < chunk_quads; j++) {
					for (int i = 0; i < chunk_quads; i++) {
						const Vector3 w = gt.xform(Vector3(origin.x + (cx * chunk_quads + i + 0.5f) * spacing, 0, origin.y + (cz * chunk_quads + j + 0.5f) * spacing));
						bool h = false;
						if (gen->has_holes_in(Rect2(w.x, w.z, 0, 0).grow(spacing))) {
							real_t ylo = 1e30, yhi = -1e30;
							for (int k = 0; k < 4; k++) {
								const Vector3 cw3 = gt.xform(Vector3(origin.x + (cx * chunk_quads + i + (k & 1)) * spacing, 0, origin.y + (cz * chunk_quads + j + ((k >> 1) & 1)) * spacing));
								const real_t hy = gen->get_height(cw3);
								ylo = MIN(ylo, hy);
								yhi = MAX(yhi, hy);
							}
							h = gen->is_hole_span(w.x, w.z, ylo, yhi);
						}
						f[j * chunk_quads + i] = h ? 1 : 0;
						any = any || h;
					}
				}
			}
			const LocalVector<uint8_t> *old = chunk_holes.getptr(ci);
			bool same = (old == nullptr) == !any;
			if (same && any) {
				for (int k = 0; k < chunk_quads * chunk_quads && same; k++) {
					same = (*old)[k] == f[k];
				}
			}
			if (same) {
				continue;
			}
			if (any) {
				chunk_holes[ci] = f;
			} else {
				chunk_holes.erase(ci);
			}
			_bump_chunk_gen(ci);
			if (chunks[ci].body.is_valid()) {
				_free_collision(ci);
			}
			lods_dirty = true;
		}
	}
	_update_collision();
}

void Landscape3D::set_source(const NodePath &p_path) {
	if (source == p_path) {
		return;
	}
	source = p_path;
	if (is_inside_tree()) {
		_auto_connect();
	}
}

void Landscape3D::set_height_image(const Ref<Image> &p_image) {
	if (height_image == p_image) {
		return;
	}
	height_image = p_image;
	if (is_inside_tree() && source.is_empty()) {
		_auto_connect();
	}
}

void Landscape3D::set_auto_rebuild(bool p_enable) {
	if (auto_rebuild == p_enable) {
		return;
	}
	auto_rebuild = p_enable;
	if (is_inside_tree()) {
		_auto_connect();
	}
}

// Follows the source's "generated" (a TerrainGenerator3D's, or a script's own signal of that name), and queues the first
// build when there are heights and nothing is drawn.
void Landscape3D::_auto_connect() {
	_auto_disconnect();
	update_configuration_warnings();
	if (!auto_rebuild || !is_inside_tree()) {
		return;
	}
	Node *src = source.is_empty() ? nullptr : get_node_or_null(source);
	TerrainGenerator3D *gen = Object::cast_to<TerrainGenerator3D>(src);
	if (src && (gen || src->has_signal(SNAME("generated")))) {
		src->connect(SNAME("generated"), callable_mp(this, &Landscape3D::_on_source_generated));
		auto_source = src->get_instance_id();
	}
	if (gen) {
		gen->update_configuration_warnings(); // drawn now: no terrain node needed
		if (gen->has_result() && chunks.is_empty()) {
			_on_source_generated();
		}
	} else if ((src || height_image.is_valid()) && chunks.is_empty()) {
		// Later, as the source's script may still fill its heights in _ready().
		WorldProgress::call_soon(callable_mp(this, &Landscape3D::_auto_first_build));
	}
}

void Landscape3D::_auto_disconnect() {
	if (Object *src = ObjectDB::get_instance(auto_source)) {
		const Callable cb = callable_mp(this, &Landscape3D::_on_source_generated);
		if (src->is_connected(SNAME("generated"), cb)) {
			src->disconnect(SNAME("generated"), cb);
			if (TerrainGenerator3D *gen = Object::cast_to<TerrainGenerator3D>(src)) {
				gen->update_configuration_warnings();
			}
		}
	}
	auto_source = ObjectID();
}

// The first build from heights that no generator announces: any node with sample_heights(), or height_image. A source
// with has_result() is waited for until it says so (its "generated" then builds).
void Landscape3D::_auto_first_build() {
	if (rebuild_pending || !auto_rebuild || !is_inside_tree() || !chunks.is_empty()) {
		return; // built by a script meanwhile, or no longer wanted
	}
	if (!source.is_empty()) {
		Node *src = get_node_or_null(source);
		if (!src || Object::cast_to<TerrainGenerator3D>(src) || !_can_sample(src)) {
			return; // the configuration warnings say so
		}
		if (src->has_method(SNAME("has_result")) && !bool(src->call(SNAME("has_result")))) {
			return;
		}
	} else if (height_image.is_null() || height_image->is_empty()) {
		return;
	}
	rebuild_pending = true;
	_auto_rebuild();
}

// Whether a node can be asked for heights now: in the editor a script without @tool has the method but does not run.
bool Landscape3D::_can_sample(const Node *p_source) {
	const ScriptInstance *script = p_source->get_script_instance();
	return p_source->has_method(SNAME("sample_heights")) && !(script && script->is_placeholder());
}

PackedStringArray Landscape3D::get_configuration_warnings() const {
	PackedStringArray warnings = Node3D::get_configuration_warnings();
	if (!is_inside_tree()) {
		return warnings;
	}
	if (source.is_empty()) {
		if (height_image.is_null() || height_image->is_empty()) {
			warnings.push_back(RTR("There are no heights to draw: set source to a TerrainGenerator3D or another node with sample_heights(), or set height_image."));
		}
		return warnings;
	}
	const Node *src = get_node_or_null(source);
	if (!src) {
		warnings.push_back(RTR("The source node was not found."));
	} else if (!src->has_method(SNAME("sample_heights"))) {
		warnings.push_back(RTR("The source has no sample_heights(origin, spacing, size), so there are no heights to draw. Use a TerrainGenerator3D, or a script with that method."));
	} else if (!_can_sample(src)) {
		warnings.push_back(RTR("The source's script does not run in the editor, so the ground only shows in the running game. Add @tool to that script to see it here."));
	}
	return warnings;
}

void Landscape3D::_on_source_generated() {
	if (rebuild_pending) {
		return;
	}
	// Touch-ups that know their area: only the chunks there are read again.
	const TerrainGenerator3D *gen = Object::cast_to<TerrainGenerator3D>(source.is_empty() ? nullptr : get_node_or_null(source));
	if (gen && gen->is_touching_up() && !chunks.is_empty() && gen->get_last_touch_up_rect().has_area()) {
		_queue_refresh(gen->get_last_touch_up_rect());
		return;
	}
	rebuild_pending = true;
	// In the editor on the next frame, outside the deferred calls, so its progress can show.
	WorldProgress::call_soon(callable_mp(this, &Landscape3D::_auto_rebuild));
}

void Landscape3D::_auto_rebuild() {
	if (!rebuild_pending || !is_inside_tree()) {
		rebuild_pending = false;
		return;
	}
	if (WorldProgress::is_busy()) {
		WorldProgress::call_soon(callable_mp(this, &Landscape3D::_auto_rebuild)); // after the long step drawing
		return;
	}
	rebuild();
}

// A TerrainMaterial3D drawn on a generator's ground reads that generator's geology and erosion detail.
void Landscape3D::_auto_material(Node *p_source) {
	TerrainGenerator3D *gen = Object::cast_to<TerrainGenerator3D>(p_source);
	if (!gen || !gen->has_result() || material.is_null() || !material->has_method(SNAME("use_generator"))) {
		return;
	}
	if (Object::cast_to<Object>(material->call(SNAME("get_generator"))) == gen) {
		return;
	}
	material->call(SNAME("use_generator"), gen);
	material->call(SNAME("update_shader"));
}

Callable Landscape3D::get_rebuild_button() {
	return callable_mp(this, &Landscape3D::rebuild);
}

bool Landscape3D::rebuild() {
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	rebuild_pending = false;
	// The whole ground may change: no page is read again until it is baked again (coarse level first).
	if (virtual_texture.is_valid()) {
		virtual_texture->invalidate(Rect2(-1e9, -1e9, 2e9, 2e9));
	}
	WorldProgress progress("landscape", RTR("Building the ground"), 100);
	clear();
	// Valid points from the source (vw x vh), then the grid rounded up to whole chunks, clamped at the far edges.
	Ref<Image> img;
	Node *src = source.is_empty() ? nullptr : get_node_or_null(source);
	_auto_material(src);
	edit_source.store(src ? uint64_t(src->get_instance_id()) : 0);
	if (src) {
		ERR_FAIL_COND_V_MSG(!src->has_method("sample_heights"), false, "Landscape3D: the source needs sample_heights(origin, spacing, size), as TerrainGenerator3D has.");
		if (src->has_method("get_world_rect")) {
			const Rect2 rect = src->call("get_world_rect");
			origin = rect.position;
			vw = int(Math::floor(rect.size.x / spacing)) + 1;
			vh = int(Math::floor(rect.size.y / spacing)) + 1;
		}
	} else if (height_image.is_valid() && !height_image->is_empty()) {
		img = height_image->duplicate();
		if (img->is_compressed()) {
			img->decompress();
		}
		img->convert(Image::FORMAT_RF);
		vw = img->get_width();
		vh = img->get_height();
	}
	ERR_FAIL_COND_V_MSG(vw < 2 || vh < 2, false, "Landscape3D: no heights (set source to a TerrainGenerator3D, or height_image).");
	cw = MAX(1, (vw - 2) / chunk_quads + 1);
	ch = MAX(1, (vh - 2) / chunk_quads + 1);
	const int new_gw = cw * chunk_quads + 1, new_gh = ch * chunk_quads + 1;
	int max_levels = 1;
	while ((chunk_quads >> max_levels) >= 2 && max_levels < 8) {
		max_levels++;
	}
	levels = MIN(lod_levels, max_levels);
	// Paged when streamed from a generator and the whole grid would not fit the pool.
	paged = stream_heights && Object::cast_to<TerrainGenerator3D>(src) && levels > COARSE + 1 && double(new_gw) * new_gh * sizeof(float) > height_pool_mb * 1024.0 * 1024.0;
	if (paged) {
		ERR_FAIL_COND_V_MSG(int64_t((new_gw - 1) / 4 + 1) * ((new_gh - 1) / 4 + 1) > 256 * 1024 * 1024, false, "Landscape3D: grid too large even paged; raise spacing.");
	} else {
		ERR_FAIL_COND_V_MSG(int64_t(new_gw) * new_gh > 256 * 1024 * 1024, false, "Landscape3D: grid too large; raise spacing.");
	}
	{
		RWLockWrite hl(heights_lock);
		gw = new_gw;
		gh = new_gh;
		if (paged) {
			cgw = (gw - 1) / 4 + 1;
			cgh = (gh - 1) / 4 + 1;
			coarse.resize(cgw * cgh);
			heights.clear();
		} else {
			heights.resize(gw * gh);
		}
		// The run-time edits: a saved layer read now, and one made on another grid moved onto this one, before the
		// heights are read (each read adds it).
		if (!edit_data_pending.is_empty()) {
			HashMap<Vector2i, EditTile> loaded;
			Vector2 lo = origin;
			real_t ls = spacing;
			if (_parse_edit_data(edit_data_pending, loaded, lo, ls)) {
				edit_tiles = loaded;
				edit_origin = lo;
				edit_spacing = ls;
			}
			edit_data_pending.clear();
		}
		_move_edits_to_grid();
		_edit_bounds();
		edit_gen++;
		edit_state_hash = 0;
		_bump_height_gen();
	}
	for (int l = 0; l < levels; l++) {
		const bool fresh = indices[l][0].is_empty();
		for (int m = 0; m < 16; m++) {
			_indices(l, m);
		}
		if (fresh || (measure_taps[l][0].is_empty() && l > 0)) {
			_build_measure_taps(l, 1);
			_build_measure_taps(l, 4);
		}
	}
	chunks.resize(cw * ch);
	vt_heights_dirty = true;
	vt_ranges_stale = true;
	_build_breaklines();
	TerrainGenerator3D *gen = Object::cast_to<TerrainGenerator3D>(src);
	const bool streaming = stream_heights && gen && levels > COARSE + 1;
	WorkerThreadPool *pool = WorkerThreadPool::get_singleton();
	bool quick = false; // quick look: rough blocks, tile gaps measured on workers
	if (streaming) {
		// The 4 m grid first, the rest interpolated until read. Paged, in blocks kept in the world cache.
		page_cache_base = String();
		pages_loaded.store(0);
		pages_computed.store(0);
		// Not paged, the heights are kept as computed (floats, bit for bit) under their own base and stage, so a warm
		// launch reads the whole grid instead of sampling the generator again (issue 431: about 16 s of setup).
		if (WorldCache::is_enabled()) {
			WorldCacheKey key("land_heights_base");
			if (key.object(gen)) {
				const CharString result = gen->get_result_key().utf8();
				key.bytes(result.get_data(), result.length());
				const double place[] = { double(origin.x), double(origin.y), double(spacing) };
				key.bytes(place, sizeof(place));
				const int32_t dims[] = { vw, vh, gw, gh, chunk_quads, COARSE_BLOCK, 256 };
				key.bytes(dims, sizeof(dims));
				if (!paged) {
					key.value(int32_t(1)); // full floats, not 1/256 m steps
				}
				page_cache_base = key.finish();
			}
		}
		WorkerThreadPool::GroupID g;
		if (paged) {
			// Quick look: rough blocks now (cached ones in full), the rest read in full on workers (_launch_blocks).
			// Otherwise every block in full before the first frame.
			quick = quick_look == 2 || (quick_look == 1 && Engine::get_singleton()->is_editor_hint());
			const int blocks = ((cgw + COARSE_BLOCK - 1) / COARSE_BLOCK) * ((cgh + COARSE_BLOCK - 1) / COARSE_BLOCK);
			block_exact.resize(blocks);
			memset(block_exact.ptr(), 0, blocks);
			blocks_done.store(0);
			g = pool->add_template_group_task(this, quick ? &Landscape3D::_rough_block_task : &Landscape3D::_coarse_block_task, (void *)gen, blocks, -1, true, SNAME("Landscape3D"));
		} else {
			g = pool->add_template_group_task(this, &Landscape3D::_coarse_task, (void *)gen, (gh - 1) / 4 + 1, -1, true, SNAME("Landscape3D"));
		}
		const int total = paged ? int(block_exact.size()) : 0;
		while (!pool->is_group_task_completed(g)) {
			progress.step(total > 0 ? vformat(RTR("Reading the heights: %d of %d pieces"), blocks_done.load(), total) : RTR("Reading the heights"), total > 0 ? 80 * blocks_done.load() / total : 0);
			OS::get_singleton()->delay_usec(10000);
		}
		pool->wait_for_group_task_completion(g);
		blocks_rough = 0;
		for (uint32_t b = 0; b < block_exact.size(); b++) {
			blocks_rough += block_exact[b] ? 0 : 1;
		}
		if (!paged) {
			g = pool->add_template_group_task(this, &Landscape3D::_fill_task, (void *)nullptr, gh, -1, true, SNAME("Landscape3D"));
			pool->wait_for_group_task_completion(g);
		}
	} else {
		if (src) {
			const Ref<Image> got = src->call("sample_heights", origin, spacing, Vector2i(vw, vh));
			ERR_FAIL_COND_V(got.is_null() || got->get_width() != vw || got->get_height() != vh, false);
			img = got;
		}
		const float *in = reinterpret_cast<const float *>(img->get_data().ptr());
		for (int z = 0; z < gh; z++) {
			const int zz = MIN(z, vh - 1);
			for (int x = 0; x < gw; x++) {
				const float h = in[zz * vw + MIN(x, vw - 1)];
				heights[z * gw + x] = Math::is_nan(h) ? 0.0f : h;
			}
		}
	}
	if (!paged) {
		RWLockWrite hl(heights_lock);
		_stamp_breaklines(heights.ptr(), gw, 0, 0, gw, gh);
		// The edits over the whole grid (paged, each block of the 4 m grid took them as it was read).
		_add_edits(0, 0, 1, gw, gh, heights.ptr(), gw);
	}
	_bump_height_gen(); // the heights filled in
	const uint64_t t_src = OS::get_singleton()->get_ticks_usec();
	progress.step(RTR("Measuring"), 82);
	WorkerThreadPool::GroupID g = pool->add_template_group_task(this, &Landscape3D::_measure_task, (void *)nullptr, cw * ch, -1, true, SNAME("Landscape3D"));
	pool->wait_for_group_task_completion(g);
	if (streaming) {
		stream_source = gen->get_instance_id();
		const Callable cb = callable_mp(this, &Landscape3D::_on_source_changing);
		// A touch-up stops the reads but keeps the source (and its connections), so a rebuild after one finds them.
		if (!gen->is_connected(SNAME("changing"), cb)) {
			gen->connect(SNAME("changing"), cb);
		}
		if (!gen->is_connected(SceneStringName(tree_exiting), cb)) {
			gen->connect(SceneStringName(tree_exiting), cb);
		}
		for (Chunk &c : chunks) {
			c.fine = false;
			for (int l = 0; l < COARSE; l++) {
				c.error[l] = UNREAD;
			}
			memcpy(c.coarse_error, c.error, sizeof(c.error));
			c.coarse_min = c.min_h;
			c.coarse_max = c.max_h;
		}
		coarse_chunks = int(chunks.size());
		// How much the 4 m grid misses: read a sparse set of chunks in full and compare their errors.
		LocalVector<int> samples;
		// Every 8th chunk; on a world whose droplet tiles are eroded on demand, at most about 16 (each sample erodes
		// the tiles under it, and every 8th chunk of a large world crosses nearly all of them).
		int stride = 8;
		if (gen->is_tile_erosion_lazy()) {
			while ((cw / stride + 1) * (ch / stride + 1) > 16) {
				stride *= 2;
			}
		}
		for (int z = MIN(3, ch / 2); z < ch; z += stride) {
			for (int x = MIN(3, cw / 2); x < cw; x += stride) {
				samples.push_back(z * cw + x);
			}
		}
		if (paged && blocks_rough > 0) {
			// Quick look: the estimate is made on workers (_launch_miss) while the rough ground is drawn.
			miss_samples = samples;
			miss_pending = true;
			memset(coarse_miss, 0, sizeof(coarse_miss));
			detail_estimate = 0.0f;
		} else {
			LocalVector<float> before;
			for (int i : samples) {
				for (int l = COARSE; l < levels; l++) {
					before.push_back(chunks[i].error[l]);
				}
			}
			_read_chunks(samples);
			// Per level: the most a read chunk's error grew over its 4 m estimate (with a margin, _apply_miss).
			float miss[8] = {};
			for (uint32_t s = 0; s < samples.size(); s++) {
				for (int l = COARSE; l < levels; l++) {
					miss[l] = MAX(miss[l], chunks[samples[s]].error[l] - before[s * (levels - COARSE) + l - COARSE]);
				}
			}
			_apply_miss(miss, false);
		}
	}
	progress.step(RTR("Tiles"), 90);
	_build_tiles(paged && quick && MIN(COARSE, levels - 1) >= 2);
	progress.step(RTR("The first view"), 94);
	const uint64_t t_measure = OS::get_singleton()->get_ticks_usec();
	_create_instances();
	Camera3D *cam = _camera();
	if (cam && cam->get_viewport()) {
		// Reads what the first view needs before showing it, so the first frame is exact.
		const Transform3D xf = cam->get_global_transform();
		const Projection pr = cam->get_camera_projection();
		const real_t vp_h = cam->get_viewport()->get_visible_rect().size.y;
		_update_lods(xf, pr, vp_h, 3);
	} else {
		// No camera yet: the coarsest level everywhere (cheap); the first camera refines it.
		drawn_flag.resize(chunks.size());
		target_lod.resize(chunks.size());
		target_mask.resize(chunks.size());
		drawn_chunks.clear();
		for (uint32_t i = 0; i < chunks.size(); i++) {
			drawn_flag[i] = 1;
			drawn_chunks.push_back(int(i));
			target_lod[i] = levels - 1;
			target_mask[i] = 0;
		}
		_create_instances();
		for (uint32_t i = 0; i < chunks.size(); i++) {
			_set_chunk_mesh(i, levels - 1, 0);
		}
		prev_drawn_chunks = drawn_chunks;
	}
	if (TerrainGenerator3D *hg = Object::cast_to<TerrainGenerator3D>(src)) {
		hole_source = hg->get_instance_id();
		const Callable hcb = callable_mp(this, &Landscape3D::_on_holes_changed);
		if (!hg->is_connected(SNAME("holes_changed"), hcb)) {
			hg->connect(SNAME("holes_changed"), hcb);
		}
		if (hg->get_hole_count() > 0) {
			_refresh_holes(Rect2(-1e9, -1e9, 2e9, 2e9));
		}
	}
	_update_collision();
	update_gizmos();
	const uint64_t t_end = OS::get_singleton()->get_ticks_usec();
	last_build_msec = double(t_end - t0) / 1000.0;
	last_source_msec = double(t_src - t0) / 1000.0;
	last_measure_msec = double(t_measure - t_src) / 1000.0;
	return true;
}

int Landscape3D::get_chunk_lod(const Vector2i &p_chunk) const {
	ERR_FAIL_COND_V(p_chunk.x < 0 || p_chunk.y < 0 || p_chunk.x >= cw || p_chunk.y >= ch, -1);
	return chunks[p_chunk.y * cw + p_chunk.x].lod;
}

int Landscape3D::get_chunk_edge_mask(const Vector2i &p_chunk) const {
	ERR_FAIL_COND_V(p_chunk.x < 0 || p_chunk.y < 0 || p_chunk.x >= cw || p_chunk.y >= ch, -1);
	return chunks[p_chunk.y * cw + p_chunk.x].mask & 15;
}

bool Landscape3D::is_chunk_loaded(const Vector2i &p_chunk) const {
	ERR_FAIL_COND_V(p_chunk.x < 0 || p_chunk.y < 0 || p_chunk.x >= cw || p_chunk.y >= ch, false);
	return chunks[p_chunk.y * cw + p_chunk.x].fine;
}

real_t Landscape3D::get_chunk_lod_error(const Vector2i &p_chunk, int p_level) const {
	ERR_FAIL_COND_V(p_chunk.x < 0 || p_chunk.y < 0 || p_chunk.x >= cw || p_chunk.y >= ch, -1.0);
	ERR_FAIL_INDEX_V(p_level, levels, -1.0);
	return chunks[p_chunk.y * cw + p_chunk.x].error[p_level];
}

// The drawn triangles of a chunk in global space, three points each.
PackedVector3Array Landscape3D::get_chunk_triangles(const Vector2i &p_chunk) const {
	PackedVector3Array out;
	ERR_FAIL_COND_V(p_chunk.x < 0 || p_chunk.y < 0 || p_chunk.x >= cw || p_chunk.y >= ch, out);
	const Chunk &c = chunks[p_chunk.y * cw + p_chunk.x];
	const LocalVector<int> &idx = indices[c.lod][c.mask & 15];
	ERR_FAIL_COND_V(idx.is_empty(), out);
	const Transform3D xf = is_inside_tree() ? get_global_transform() : Transform3D();
	const int s = 1 << c.lod;
	const int row = (chunk_quads >> c.lod) + 1;
	out.resize(idx.size());
	Vector3 *w = out.ptrw();
	for (uint32_t i = 0; i < idx.size(); i++) {
		const int x = p_chunk.x * chunk_quads + (idx[i] % row) * s;
		const int z = p_chunk.y * chunk_quads + (idx[i] / row) * s;
		w[i] = xf.xform(Vector3(origin.x + x * spacing, _h(x, z), origin.y + z * spacing));
	}
	return out;
}

// Every drawn triangle (chunks and quadtree tiles, the plain fan layout: edges as drawn, interior diagonals as
// the unbent fan), in global space: for crack checks.
PackedVector3Array Landscape3D::get_drawn_triangles() const {
	PackedVector3Array out;
	const Transform3D xf = is_inside_tree() ? get_global_transform() : Transform3D();
	auto emit = [&](int p_gx, int p_gz, int p_step, int p_layout, int p_mask) {
		const LocalVector<int> &idx = indices[p_layout][p_mask & 15];
		const int row = (chunk_quads >> p_layout) + 1;
		for (uint32_t i = 0; i < idx.size(); i++) {
			const int x = p_gx + (idx[i] % row) * p_step;
			const int z = p_gz + (idx[i] / row) * p_step;
			out.push_back(xf.xform(Vector3(origin.x + x * spacing, _h(x, z), origin.y + z * spacing)));
		}
	};
	for (uint32_t i = 0; i < chunks.size(); i++) {
		const Chunk &c = chunks[i];
		if (c.mesh_key != UINT64_MAX) {
			emit((i % cw) * chunk_quads, (i / cw) * chunk_quads, 1 << c.lod, c.lod, c.mask);
		}
	}
	for (const KeyValue<uint32_t, TileDraw> &kv : tile_draws) {
		const int k = int(kv.key >> 28), d = int((kv.key >> 24) & 15), ti = int(kv.key & 0xFFFFFF);
		if (kv.value.mesh_key == UINT64_MAX) {
			continue;
		}
		const int b = d - k, m = 1 << k;
		const int gx = (ti % tile_w[d]) * (chunk_quads << d), gz = (ti / tile_w[d]) * (chunk_quads << d);
		for (int pz = 0; pz < m; pz++) {
			for (int px = 0; px < m; px++) {
				emit(gx + px * (chunk_quads << b), gz + pz * (chunk_quads << b), 1 << (levels - 1 + b), levels - 1, k == 0 ? kv.value.mask : int(kv.value.masks[pz * m + px]));
			}
		}
	}
	return out;
}

// Level 0 ground under a global point, bilinear between the grid heights.
Landscape3D *Landscape3D::vt_owner = nullptr;

// The ground material's virtual texture (docs/ideas/terrain-virtual-texture.md): pages of its layer blend round the
// camera, baked by the material's bake pass and read by every pass in place of the blend.
// The virtual texture's side pages finer than its cells: the height range and steep faces' sides from the grid
// points round p_rect (one point past each edge, so a face across the edge counts), widened by the relief.
void Landscape3D::_vt_fine_range(void *p_self, const Rect2 &p_rect, float &r_lo, float &r_hi, float *r_side_lo, float *r_side_hi, uint8_t &r_face) {
	const Landscape3D *self = static_cast<const Landscape3D *>(p_self);
	RWLockRead hl(self->heights_lock); // the pages' walk asks from a worker
	const real_t sp = self->spacing;
	const int x0 = CLAMP(int(Math::floor((p_rect.position.x - self->vt_grid_origin.x) / sp)), 0, self->gw - 1);
	const int z0 = CLAMP(int(Math::floor((p_rect.position.y - self->vt_grid_origin.z) / sp)), 0, self->gh - 1);
	const int x1 = CLAMP(int(Math::ceil((p_rect.get_end().x - self->vt_grid_origin.x) / sp)), 0, self->gw - 1);
	const int z1 = CLAMP(int(Math::ceil((p_rect.get_end().y - self->vt_grid_origin.z) / sp)), 0, self->gh - 1);
	float lo = 1e30f, hi = -1e30f;
	float slo[4] = { 1e30f, 1e30f, 1e30f, 1e30f }, shi[4] = { -1e30f, -1e30f, -1e30f, -1e30f };
	uint8_t face = 0;
	const float face_step = 0.84f * float(sp); // tan 40 degrees, as _measure()
	auto steep_step = [&](float p_a, float p_b, int p_side) {
		face |= uint8_t(1 << p_side);
		slo[p_side] = MIN(slo[p_side], MIN(p_a, p_b));
		shi[p_side] = MAX(shi[p_side], MAX(p_a, p_b));
	};
	for (int z = z0; z <= z1; z++) {
		for (int x = x0; x <= x1; x++) {
			const float h = self->_h(x, z);
			lo = MIN(lo, h);
			hi = MAX(hi, h);
			if (x < x1) {
				const float n = self->_h(x + 1, z);
				if (Math::abs(n - h) > face_step) {
					steep_step(h, n, n < h ? 0 : 1);
				}
			}
			if (z < z1) {
				const float n = self->_h(x, z + 1);
				if (Math::abs(n - h) > face_step) {
					steep_step(h, n, n < h ? 2 : 3);
				}
			}
		}
	}
	const float margin = float(MAX(self->cliff_relief, self->bank_relief)) + 0.5f;
	const float y = float(self->vt_grid_origin.y);
	r_lo = lo + y - margin;
	r_hi = hi + y + margin;
	for (int k = 0; k < 4; k++) {
		r_side_lo[k] = slo[k] + y - margin;
		r_side_hi[k] = shi[k] + y + margin;
	}
	r_face = face;
}

void Landscape3D::_update_virtual_texture(Camera3D *p_camera) {
	const bool want = GLOBAL_GET_CACHED(bool, "rendering/terrain/virtual_texture/enabled") && RenderingDevice::get_singleton() && material.is_valid() && material->get_class_name() == SNAME("TerrainMaterial3D") && !chunks.is_empty() && is_visible_in_tree() && get_world_3d().is_valid() && p_camera && p_camera->get_viewport();
	if (!want || (vt_owner && vt_owner != this)) {
		if (vt_owner == this) {
			_clear_virtual_texture();
		}
		return;
	}
	vt_owner = this;
	if (virtual_texture.is_null()) {
		virtual_texture.instantiate();
		virtual_texture->set_fine_range(&Landscape3D::_vt_fine_range, this);
	}
	// A new ground material, or a change to this one (its layers, scans, season), bakes every page again.
	if (vt_material != material) {
		const Callable changed = callable_mp(this, &Landscape3D::_vt_material_changed);
		if (vt_material.is_valid() && vt_material->is_connected(CoreStringName(changed), changed)) {
			vt_material->disconnect(CoreStringName(changed), changed);
		}
		if (vt_material.is_valid()) {
			vt_material->call("set_vt_driven", false);
			vt_material->call(SNAME("set_page_draw"), 0);
		}
		vt_material = material;
		vt_material->connect(CoreStringName(changed), changed);
		vt_material->call("set_vt_driven", true); // bounces may read pages only (TerrainMaterial3D TM_VT_ANY)
		if (GLOBAL_GET_CACHED(bool, "rendering/terrain/virtual_texture/page_shader")) {
			vt_material->call(SNAME("get_page_material")); // its shader is built now, not when the first tile takes it
		}
		virtual_texture->invalidate_all();
	}
	virtual_texture->walk_finish(); // it reads what is set here
	virtual_texture->set_atlas_pages(GLOBAL_GET_CACHED(int, "rendering/terrain/virtual_texture/cache_pages"));
	// Fewer bakes while the view is served only where a page not held costs no more than a coarser one's look: with the
	// blend as the way out, every pixel left to it costs more than its bake.
	virtual_texture->set_bake_budget(GLOBAL_GET_CACHED(int, "rendering/terrain/virtual_texture/bake_budget"), GLOBAL_GET_CACHED(bool, "rendering/terrain/virtual_texture/always_pages") ? GLOBAL_GET_CACHED(int, "rendering/terrain/virtual_texture/steady_bake_budget") : 0);
	virtual_texture->set_bake_group_size(GLOBAL_GET_CACHED(int, "rendering/terrain/virtual_texture/bake_group_size"));
	virtual_texture->set_compress(GLOBAL_GET_CACHED(bool, "rendering/terrain/virtual_texture/compression"));
	const bool side_pages = GLOBAL_GET_CACHED(bool, "rendering/terrain/virtual_texture/side_pages");
	virtual_texture->set_side_pages(side_pages);
	virtual_texture->set_side_margin(spacing + MAX(cliff_relief, bank_relief));
	virtual_texture->set_paused(!GLOBAL_GET_CACHED(bool, "rendering/terrain/virtual_texture/reads"));
	virtual_texture->set_feedback(GLOBAL_GET_CACHED(bool, "rendering/terrain/virtual_texture/feedback"));
	// A path traced view traces the ledges' shadows and reads no horizon: a moving sun then bakes no page again.
	const Ref<World3D> w3d = p_camera->get_world_3d();
	const Ref<Environment> env = p_camera->get_environment().is_valid() ? p_camera->get_environment() : (w3d.is_valid() ? (w3d->get_environment().is_valid() ? w3d->get_environment() : w3d->get_fallback_environment()) : Ref<Environment>());
	const bool path_traced = p_camera->get_viewport()->is_using_pathtracing() && env.is_valid() && env->is_pathtracing_enabled();
	virtual_texture->set_ledge_shadow(!path_traced && bool(material->get(SNAME("cliff_self_shadow"))));
	virtual_texture->set_relief(bool(material->get(SNAME("relief_displacement"))) && GLOBAL_GET_CACHED(bool, "rendering/pathtracing/tessellated_displacement"));
	// Without side pages a page from above stretches down a cliff: faces past 50 degrees keep the blend per pixel.
	const float max_slope = GLOBAL_GET_CACHED(float, "rendering/terrain/virtual_texture/max_slope");
	virtual_texture->set_max_slope(side_pages ? max_slope : MIN(max_slope, 50.0f));
	// The scans' anisotropic filtering (the project's level, 2^n), within what the pages' borders allow.
	virtual_texture->set_anisotropy(float(1 << CLAMP(GLOBAL_GET_CACHED(int, "rendering/textures/default_filters/anisotropic_filtering_level"), 0, 4)));
	const Transform3D gx = get_global_transform();
	const Vector3 grid_origin(gx.origin.x + origin.x, gx.origin.y, gx.origin.z + origin.y);
	const Vector2 vt_lift(gx.origin.y, MAX(cliff_relief, bank_relief));
	if (vt_ranges_stale || grid_origin != vt_grid_origin || vt_lift != vt_ranges_lift) {
		vt_ranges_stale = false;
		vt_ranges_lift = vt_lift;
		virtual_texture->ranges_changed();
	}
	vt_grid_origin = grid_origin;
	// The world's plan from the chunk grid (fixed between rebuilds; the meshes' bounds move as LODs and tiles build,
	// and a new plan drops every page), its height range from the bounds.
	const AABB bounds = gx.xform(get_aabb());
	const real_t grid_cs = chunk_quads * spacing;
	const AABB world(Vector3(gx.origin.x + origin.x, bounds.position.y, gx.origin.z + origin.y), Vector3(cw * grid_cs, bounds.size.y, ch * grid_cs));
	// The chunks' height ranges, read again once heights streamed in or were edited (every 30 frames at most: it walks
	// every chunk), widened by the relief the mesh carries (cliff and bank relief, terracettes).
	if (vt_heights_frame == 0 || ((vt_heights_dirty || vt_lift != vt_heights_lift) && frame - vt_heights_frame >= 30)) {
		vt_heights_frame = frame;
		vt_heights_dirty = false;
		vt_heights_lift = vt_lift;
		TerrainVirtualTexture::HeightGrid hg;
		hg.width = cw;
		hg.height = ch;
		const real_t cs = chunk_quads * spacing;
		hg.rect = Rect2(Vector2(gx.origin.x + origin.x, gx.origin.z + origin.y), Vector2(cw * cs, ch * cs));
		hg.lo.resize(cw * ch);
		hg.hi.resize(cw * ch);
		hg.tan_width = cw * STEEP_CELLS;
		hg.tan_height = ch * STEEP_CELLS;
		const int sub_n = hg.tan_width * hg.tan_height;
		hg.tan.resize(sub_n);
		hg.face.resize(sub_n);
		hg.sub_lo.resize(sub_n * 4);
		hg.sub_hi.resize(sub_n * 4);
		for (int k = 0; k < sub_n; k++) {
			hg.tan[k] = 0.0f;
			hg.face[k] = 0;
			for (int sd = 0; sd < 4; sd++) {
				hg.sub_lo[sd * sub_n + k] = 0.0f;
				hg.sub_hi[sd * sub_n + k] = 0.0f;
			}
		}
		const float margin = float(MAX(cliff_relief, bank_relief)) + 2.0f;
		hg.world_lo = 1e30f;
		hg.world_hi = -1e30f;
		for (int i = 0; i < cw * ch && i < int(chunks.size()); i++) {
			hg.lo[i] = chunks[i].min_h + float(gx.origin.y) - margin;
			hg.hi[i] = chunks[i].max_h + float(gx.origin.y) + margin;
			const int cx = i % cw, cz = i / cw;
			const SteepCells &sc = chunks[i].steep;
			const float span = chunks[i].max_h - chunks[i].min_h;
			for (int k = 0; k < STEEP_CELLS * STEEP_CELLS; k++) {
				const int si = (cz * STEEP_CELLS + k / STEEP_CELLS) * hg.tan_width + cx * STEEP_CELLS + k % STEEP_CELLS;
				hg.tan[si] = Math::tan(MIN(float(sc.angle[k]) / 255.0f, 0.995f) * float(Math::PI * 0.5));
				hg.face[si] = sc.face[k];
				for (int sd = 0; sd < 4; sd++) {
					hg.sub_lo[sd * sub_n + si] = chunks[i].min_h + span * float(sc.lo[sd][k]) / 255.0f + float(gx.origin.y) - margin;
					hg.sub_hi[sd * sub_n + si] = chunks[i].min_h + span * float(sc.hi[sd][k]) / 255.0f + float(gx.origin.y) + margin;
				}
			}
			hg.world_lo = MIN(hg.world_lo, hg.lo[i]);
			hg.world_hi = MAX(hg.world_hi, hg.hi[i]);
		}
		virtual_texture->set_heights(hg);
	}
	const Projection pr = p_camera->get_camera_projection();
	// The view's height in output pixels (the 2D size times the window's stretch), and in the pixels it draws: the
	// pages are picked for the finer of the two, as the scans' mipmap bias does under an upscaler.
	const Viewport *vp = p_camera->get_viewport();
	const real_t out_h = vp->get_visible_rect().size.y * vp->get_stretch_transform().get_scale().y;
	virtual_texture->update(get_world_3d()->get_scenario(), material->get_rid(), world, p_camera->get_global_transform(), pr, out_h, vp->get_scaling_3d_scale());
	_update_page_shader(path_traced);
}

// Ground whose pages serve every pixel is drawn with a shader that has no blend per pixel (TerrainMaterial3D::
// get_page_material): its pixels run faster without the blend's code and registers, though they never took that branch.
// The raster's pixels report, through the page feedback, whether they need the blend (tm_vt_report). A chunk, tile or
// batch takes the page shader once reports have come for a few frames and none asked for the blend, and gives it up at the
// first that does; until then such a pixel reads a coarser page. All other ground shares its pixels between the two shaders
// (page_shader_split): a depth-only draw picks those the page shader serves. Only the colour pass changes (instance_geometry_set_color_material): the pages bake, the shadows and the
// path tracer draw with the ground's own material.
void Landscape3D::_update_page_shader(bool p_path_traced) {
	// Mobile's reports sample the ground at half the rate (PageFeedbackRD's turns), and it draws a tile whole with one
	// shader or the other: the split needs a depth prepass and the stencil.
	static const bool mobile = OS::get_singleton()->get_current_rendering_method() == "mobile";
	static const uint64_t RATE = mobile ? 2 : 1;
	static const uint64_t SETTLE = 16 * RATE; // frames of reports before a switch
	static const uint64_t HOLD_MISS = 16 * RATE; // a page not held: baked within a few frames
	static const uint64_t HOLD_BLEND = 120 * RATE; // small spots are not sampled each frame (one pixel in 64)
	static const uint64_t UNSEEN = 60 * RATE;
	// Every pixel from a page: nothing to pick, so nothing waits for reports. The page's horizon serves while the next sun's bakes.
	const bool always = GLOBAL_GET_CACHED(bool, "rendering/terrain/virtual_texture/always_pages");
	const bool allowed = !p_path_traced && virtual_texture.is_valid() && virtual_texture->is_ready() && (always || (virtual_texture->is_ledge_shadow_ready() && virtual_texture->is_feedback())) && GLOBAL_GET_CACHED(bool, "rendering/terrain/virtual_texture/page_shader") && GLOBAL_GET_CACHED(bool, "rendering/terrain/virtual_texture/reads");
	auto report = [&](PageShade &r_s, int p_need) {
		if (frame - r_s.seen > UNSEEN || r_s.seen == 0) {
			r_s.since = frame;
		}
		r_s.seen = frame;
		if (p_need > 0) {
			r_s.blend_until = MAX(r_s.blend_until, frame + (p_need > 1 ? HOLD_BLEND : HOLD_MISS));
		}
	};
	if (allowed) {
		HashMap<Vector2i, int> need; // each chunk's most lasting need in this readback
		const real_t cs = chunk_quads * spacing;
		Vector3i reports;
		for (const TerrainVirtualTexture::RequestCount &rc : virtual_texture->get_ground_reports()) {
			const uint64_t r = rc.request;
			reports[CLAMP(TerrainVirtualTexture::report_need(r), 0, 2)] += rc.cells;
			const Vector2 at = Vector2(TerrainVirtualTexture::report_cell(r)) * TerrainVirtualTexture::REPORT_CELL - Vector2(vt_grid_origin.x, vt_grid_origin.z);
			const Vector2i a = Vector2i((at / cs).floor());
			const Vector2i b = Vector2i(((at + Vector2(TerrainVirtualTexture::REPORT_CELL, TerrainVirtualTexture::REPORT_CELL) * 0.999) / cs).floor());
			const int n = TerrainVirtualTexture::report_need(r);
			for (int z = MAX(a.y, 0); z <= MIN(b.y, ch - 1); z++) {
				for (int x = MAX(a.x, 0); x <= MIN(b.x, cw - 1); x++) {
					int &v = need[Vector2i(x, z)];
					v = MAX(v, n);
				}
			}
		}
		if (reports != Vector3i()) {
			page_reports = reports; // every other readback has none
		}
		for (const KeyValue<Vector2i, int> &kv : need) {
			const int x = kv.key.x, z = kv.key.y;
			Chunk &c = chunks[z * cw + x];
			if (c.instance.is_valid()) {
				report(c.shade, kv.value);
				continue;
			}
			for (int d = 0; d <= tree_depth; d++) {
				const int w = d == 0 ? cw : tile_w[d];
				const uint32_t ti = uint32_t((z >> d) * w + (x >> d));
				for (int bk = 0; bk <= d && bk < 16; bk++) {
					if (TileDraw *td = tile_draws.getptr((uint32_t(bk) << 28) | (uint32_t(d) << 24) | ti)) {
						report(td->shade, kv.value);
					}
				}
			}
		}
	}
	const bool flat = GLOBAL_GET_CACHED(bool, "rendering/terrain/virtual_texture/raster_flat_test");
	const RID page = allowed ? RID(material->call(SNAME("get_page_material"), flat)) : RID();
	const bool force = flat || always || GLOBAL_GET_CACHED(bool, "rendering/terrain/virtual_texture/raster_pages_only_test");
	const bool changed = page != page_drawn;
	page_drawn = page;
	const RID pick_mat = page.is_valid() && !mobile && !force && GLOBAL_GET_CACHED(bool, "rendering/terrain/virtual_texture/page_shader_split") ? RID(material->call(SNAME("get_page_pick_material"))) : RID();
	material->call(SNAME("set_page_draw"), page.is_null() ? 0 : (flat ? 3 : (force ? 2 : (pick_mat.is_valid() ? 1 : 0)))); // TerrainMaterial3D::PageDraw
	page_shader_draws = 0;
	page_split_draws = 0;
	int draws = 0;
	auto pick = [&](RID p_instance, PageShade &r_s) {
		if (p_instance.is_null()) {
			return;
		}
		const bool whole = page.is_valid() && (force || (r_s.seen > 0 && frame - r_s.seen <= UNSEEN && frame >= r_s.since + SETTLE && frame >= r_s.blend_until));
		const uint8_t on = whole ? 1 : (pick_mat.is_valid() ? 2 : 0);
		if (on != r_s.on || (on && changed)) {
			r_s.on = on;
			RS::get_singleton()->instance_geometry_set_color_material(p_instance, on ? page : RID(), on == 2 ? pick_mat : RID());
		}
		draws++;
		page_shader_draws += on == 1 ? 1 : 0;
		page_split_draws += on == 2 ? 1 : 0;
	};
	for (int i : prev_drawn_chunks) {
		pick(chunks[i].instance, chunks[i].shade);
	}
	for (KeyValue<uint32_t, TileDraw> &kv : tile_draws) {
		pick(kv.value.instance, kv.value.shade);
	}
	perf_feature_set(PERF_GROUND_DRAWS, draws);
	perf_feature_set(PERF_GROUND_DRAWS_PAGE, page_shader_draws);
	perf_feature_set(PERF_GROUND_DRAWS_SPLIT, page_split_draws);
}

void Landscape3D::_vt_material_changed() {
	if (virtual_texture.is_valid()) {
		virtual_texture->invalidate_all();
	}
}

void Landscape3D::_clear_virtual_texture() {
	if (virtual_texture.is_valid()) {
		virtual_texture->clear();
	}
	if (vt_material.is_valid()) {
		const Callable changed = callable_mp(this, &Landscape3D::_vt_material_changed);
		if (vt_material->is_connected(CoreStringName(changed), changed)) {
			vt_material->disconnect(CoreStringName(changed), changed);
		}
		vt_material->call("set_vt_driven", false);
		vt_material->call(SNAME("set_page_draw"), 0);
		vt_material.unref();
	}
	if (vt_owner == this) {
		vt_owner = nullptr;
	}
	vt_heights_frame = 0;
	_apply_material(); // every tile back on the full shader
}

real_t Landscape3D::get_height(const Vector3 &p_position) const {
	RWLockRead hl(heights_lock);
	if (!_has_heights()) {
		return 0.0;
	}
	const Vector3 p = (is_inside_tree() ? get_global_transform().affine_inverse() : Transform3D()).xform(p_position);
	const real_t fx = (p.x - origin.x) / spacing;
	const real_t fz = (p.z - origin.y) / spacing;
	const int x = int(Math::floor(fx));
	const int z = int(Math::floor(fz));
	const real_t u = fx - x, v = fz - z;
	real_t bh;
	if (_breakline_height(fx, fz, bh)) {
		return bh; // beside a breakline: the side's own height, as the near mesh and the collision have it
	}
	return Math::lerp(Math::lerp(_h(x, z), _h(x + 1, z), float(u)), Math::lerp(_h(x, z + 1), _h(x + 1, z + 1), float(u)), float(v));
}

AABB Landscape3D::get_aabb() const {
	if (chunks.is_empty()) {
		return AABB();
	}
	float lo = 1e30f, hi = -1e30f;
	for (const Chunk &c : chunks) {
		lo = MIN(lo, c.min_h);
		hi = MAX(hi, c.max_h);
	}
	return AABB(Vector3(origin.x, lo, origin.y), Vector3((gw - 1) * spacing, hi - lo, (gh - 1) * spacing));
}

// The triangles of the chunks and tiles whose boxes the camera's frustum meets: what its colour pass is sent.
int Landscape3D::_triangles_in_view() const {
	const Camera3D *cam = is_inside_tree() ? _camera() : nullptr;
	if (!cam && !have_camera) {
		return 0;
	}
	const Transform3D inv = is_inside_tree() ? get_global_transform().affine_inverse() : Transform3D();
	const Transform3D eye = inv * (cam ? cam->get_global_transform() : last_camera);
	const Vector<Plane> planes = (cam ? cam->get_camera_projection() : last_projection).get_projection_planes(eye);
	const real_t size = chunk_quads * spacing;
	auto seen = [&](int p_x, int p_z, real_t p_size, float p_min, float p_max) {
		const Vector3 lo(origin.x + p_x * p_size, p_min, origin.y + p_z * p_size);
		const Vector3 hi(lo.x + p_size, p_max, lo.z + p_size);
		for (const Plane &pl : planes) {
			// The box's corner furthest inside the plane.
			const Vector3 corner(pl.normal.x > 0.0 ? lo.x : hi.x, pl.normal.y > 0.0 ? lo.y : hi.y, pl.normal.z > 0.0 ? lo.z : hi.z);
			if (pl.is_point_over(corner)) {
				return false;
			}
		}
		return true;
	};
	int n = 0;
	for (uint32_t i = 0; i < chunks.size(); i++) {
		const Chunk &c = chunks[i];
		if (c.mesh_key != UINT64_MAX && seen(i % cw, i / cw, size, c.min_h, c.max_h)) {
			n += meshes[c.mesh_key].triangles;
		}
	}
	for (const KeyValue<uint32_t, TileDraw> &kv : tile_draws) {
		const int depth = int((kv.key >> 24) & 15), ti = int(kv.key & 0xFFFFFF);
		const Tile &t = tiles[depth][ti];
		const MeshEntry *e = meshes.getptr(kv.value.mesh_key);
		if (e && seen(ti % tile_w[depth], ti / tile_w[depth], size * real_t(1 << depth), t.min_h, t.max_h)) {
			n += e->triangles;
		}
	}
	return n;
}

Dictionary Landscape3D::get_stats() const {
	Dictionary d;
	d["refresh_msec"] = last_refresh_msec;
	d["edit_tiles"] = edit_tiles.size();
	d["edits_pending"] = edit_queue.size();
	d["edits_applied"] = int64_t(edits_applied);
	d["last_edit_msec"] = last_edit_msec;
	d["last_edit_chunks"] = last_edit_chunks;
	d["relief_msec"] = last_relief_msec;
	d["refresh_wait_msec"] = last_refresh_wait_msec;
	d["rereads"] = int(reread_pending.size());
	d["blocks_rough"] = blocks_rough;
	d["detail_estimate_pending"] = miss_pending;
	d["tiles_pending"] = tiles_pending;
	d["refresh_chunks"] = last_refresh_chunks;
	int tris = 0;
	PackedInt32Array per_level;
	per_level.resize(levels);
	per_level.fill(0);
	for (const Chunk &c : chunks) {
		if (c.mesh_key != UINT64_MAX) {
			tris += meshes[c.mesh_key].triangles;
			per_level.set(c.lod, per_level[c.lod] + 1);
		}
	}
	int tile_tris = 0;
	for (const KeyValue<uint32_t, TileDraw> &kv : tile_draws) {
		if (const MeshEntry *e = meshes.getptr(kv.value.mesh_key)) {
			tile_tris += e->triangles;
		}
	}
	int chunk_instances = 0;
	for (const Chunk &c : chunks) {
		chunk_instances += c.instance.is_valid() ? 1 : 0;
	}
	tris += tile_tris;
	int batches = 0;
	for (const KeyValue<uint32_t, TileDraw> &kv : tile_draws) {
		batches += (kv.key >> 28) ? 1 : 0;
	}
	d["tiles"] = int(tile_draws.size());
	d["batches"] = batches;
	d["paged"] = paged;
	d["pages"] = pages;
	d["pages_dropped"] = int64_t(pages_dropped);
	d["pages_loaded"] = int64_t(pages_loaded.load());
	d["pages_computed"] = int64_t(pages_computed.load());
	d["height_mb"] = (double(heights.size() + coarse.size()) + double(pages) * (chunk_quads + 1) * (chunk_quads + 1)) * sizeof(float) / (1024.0 * 1024.0);
	d["tree_depth"] = tree_depth;
	d["page_shader_draws"] = page_shader_draws;
	d["page_split_draws"] = page_split_draws;
	d["page_reports"] = page_reports;
	if (virtual_texture.is_valid()) {
		const TerrainVirtualTexture::GroundDrawn &gd = virtual_texture->get_ground_drawn();
		d["ground_full_material"] = int64_t(gd.by[TerrainVirtualTexture::GroundDrawn::FULL]);
		d["ground_from_pages"] = int64_t(gd.by[TerrainVirtualTexture::GroundDrawn::PAGE]);
		d["ground_without_page"] = int64_t(gd.by[TerrainVirtualTexture::GroundDrawn::NO_PAGE]);
		d["ground_coarser_page"] = int64_t(gd.need[1]);
		d["ground_other_face"] = int64_t(gd.need[3] + gd.need[4]);
	}
	d["instances"] = chunk_instances + int(tile_draws.size());
	d["chunks"] = int(chunks.size());
	d["triangles"] = tris;
	d["triangles_in_view"] = _triangles_in_view();
	d["lod_error_now"] = lod_error_now;
	d["chunks_per_level"] = per_level;
	d["meshes"] = int(meshes.size());
	d["mesh_builds"] = int64_t(mesh_builds);
	d["mesh_builds_late"] = int64_t(mesh_builds_late);
	d["lod_switches"] = int64_t(lod_switches);
	d["build_msec"] = last_build_msec;
	d["source_msec"] = last_source_msec;
	d["measure_msec"] = last_measure_msec;
	d["update_usec"] = last_update_usec;
	d["picks"] = int64_t(picks);
	d["pick_skips"] = int64_t(pick_skips); // camera moves no pick was needed for (pick_slack)
	d["pick_slack"] = pick_slack;
	PackedFloat64Array parts;
	for (int i = 0; i < PICK_PARTS; i++) {
		parts.push_back(pick_parts[i]);
	}
	d["pick_restrict_counts"] = Vector3i(pick_counts[0], pick_counts[1], pick_counts[2]); // checks, splits, tiles walked
	d["pick_parts_usec"] = parts; // reset, tree walk, levels, restriction, reads, tiles, masks, batches, ready; in tiles: no-merge marks, walk, restriction, edge masks
	d["occluder_builds"] = int64_t(occluder_builds);
	d["occluder_uploads"] = int64_t(occluder_uploads);
	d["occluder_usec"] = last_occluder_usec;
	d["apply_usec"] = last_apply_usec;
	d["unread_chunks"] = coarse_chunks;
	d["chunks_streamed"] = int64_t(chunks_streamed);
	d["detail_estimate"] = detail_estimate;
	d["busy"] = mesh_group >= 0 || height_group >= 0;
	d["collision_tiles"] = collision_tiles;
	d["collision_usec"] = last_collision_usec;
	return d;
}

// The stand's ground map (docs/ideas/terrain-material.md, "Trails and rooting"): WorldStand's worn trails and boar
// rooting, rasterised round the camera for TerrainMaterial3D. Trails: the tread share (trail_at's: flat over the
// middle half, easing to the edge) times the wear their passes give. Trampling takes the field layer's cover off
// roughly as 1 - exp(-passes / P) (Cole 1995, Liddle 1997: a few hundred passes a year keep a line bare in most
// field layers), P = 300 here. Rooting: the freshness of turned soil, 1 up to a season after the boar, gone by two
// years as litter and the field layer close over it. Burn scars: years since the ground last burnt (WorldFire's
// burn_age_at, a fire in play or an authored WorldBurnScar3D), for the material's char overlay. Rebuilt when the
// camera crosses a 64 m step or the stand changes; the burn channel also when the fire reports burnt ground changed
// (only the area it names).
void Landscape3D::_update_stand_map(const Vector3 &p_camera) {
	WorldStand *st = WorldContracts::stand();
	WorldFire *fire = WorldContracts::fire();
	const bool has_fire = fire && fire->has_provider();
	// The run-time edits' marks (disturbed soil, scorch) go into the same map.
	const bool marks = has_edits.load();
	if (!st && !has_fire && !marks) {
		_clear_stand_map();
		stand_edit_gen = UINT64_MAX;
		return;
	}
	const real_t step = 64.0;
	const Vector2 origin = Vector2(Math::round(p_camera.x / step) * step, Math::round(p_camera.z / step) * step) - Vector2(STAND_SIZE, STAND_SIZE) * 0.5;
	const uint64_t gen = st ? st->get_stand_generation() : 0;
	const ObjectID sid = st ? st->get_instance_id() : ObjectID();
	const uint64_t fgen = has_fire ? fire->get_burn_generation() : 0;
	const bool moved = origin != stand_origin;
	const bool stand_changed = moved || gen != stand_generation || sid != stand_id;
	const bool fire_changed = moved || has_fire != stand_fire || fgen != stand_burn_generation;
	const bool marks_changed = moved || stand_edit_gen != (marks ? edit_gen : UINT64_MAX - 1);
	if (!stand_changed && !fire_changed && !marks_changed) {
		return;
	}
	stand_edit_gen = marks ? edit_gen : UINT64_MAX - 1;
	const int R = STAND_RES;
	const real_t texel = STAND_SIZE / real_t(R);
	const int G = int(STAND_SIZE / 2.0) + 1;
	if (stand_changed) {
		stand_origin = origin;
		stand_generation = gen;
		stand_id = sid;
		stand_trail.resize(R * R);
		memset(stand_trail.ptr(), 0, stand_trail.size());
		stand_rooting.resize(G * G);
		for (float &v : stand_rooting) {
			v = 0.0f;
		}
		stand_any = false;
		if (st) {
			stand_any = _raster_stand(st, origin, texel);
		}
	}
	if (fire_changed) {
		// Burn scars: years since the ground last burnt (WorldFire.burn_age_at), sampled every 2 m like the rooting.
		// Only the area the fire's change log names is read again when the map has not moved (a fire in play reports
		// a few times a second); everything after a move, or once the log no longer reaches back.
		Rect2i cells(0, 0, G, G);
		if (!moved && has_fire && stand_fire && stand_burn.size() == uint32_t(G * G)) {
			Rect2 area;
			if (fire->burn_changes_since(stand_burn_generation, area)) {
				const Rect2 g = Rect2(area.position - origin, area.size).grow(2.0);
				const Vector2i c0 = Vector2i(CLAMP(int(Math::floor(g.position.x / 2.0)), 0, G), CLAMP(int(Math::floor(g.position.y / 2.0)), 0, G));
				const Vector2i c1 = Vector2i(CLAMP(int(Math::ceil(g.get_end().x / 2.0)) + 1, 0, G), CLAMP(int(Math::ceil(g.get_end().y / 2.0)) + 1, 0, G));
				cells = Rect2i(c0, (c1 - c0).maxi(0));
			}
		}
		stand_burn.resize(G * G);
		if (cells.size.x == G && cells.size.y == G) {
			for (float &v : stand_burn) {
				v = -1.0f;
			}
		}
		if (has_fire) {
			for (int z = cells.position.y; z < cells.get_end().y; z++) {
				for (int x = cells.position.x; x < cells.get_end().x; x++) {
					stand_burn[z * G + x] = fire->burn_age_at(Vector3(origin.x + x * 2.0, 0.0, origin.y + z * 2.0));
				}
			}
		}
		stand_fire = has_fire;
		stand_burn_generation = fgen;
		stand_any_burn = false;
		for (const float b : stand_burn) {
			stand_any_burn = stand_any_burn || b >= 0.0f;
		}
	}
	if (!stand_any && !stand_any_burn && !marks) {
		_unpublish_stand_map();
		return;
	}
	const Transform3D stand_inv = is_inside_tree() ? get_global_transform().affine_inverse() : Transform3D();
	if (marks) {
		heights_lock.read_lock(); // the layer, read below (unlocked after the texels)
	}
	// RGBA8: r trail wear, g fresh rooting, b burn: 1 - years / BURN_YEARS (0 never burnt, so a scar as old as that
	// still reads as burnt; TerrainMaterial3D fades the char over those years), a soil an edit turned over: all of it, not
	// in patches as boar root, and its scorch is soot without a wood fire's ash.
	Vector<uint8_t> data;
	data.resize(R * R * 4);
	uint8_t *w = data.ptrw();
	auto bilerp = [&](const LocalVector<float> &p_grid, real_t p_gx, real_t p_gz, float &r_v) {
		const int ix = MIN(int(p_gx), G - 2);
		const int iz = MIN(int(p_gz), G - 2);
		const float fx = float(p_gx - ix), fz = float(p_gz - iz);
		const float r0 = Math::lerp(p_grid[iz * G + ix], p_grid[iz * G + ix + 1], fx);
		const float r1 = Math::lerp(p_grid[(iz + 1) * G + ix], p_grid[(iz + 1) * G + ix + 1], fx);
		r_v = Math::lerp(r0, r1, fz);
	};
	auto burn_v = [](float p_age) { return p_age < 0.0f ? 0.0f : 1.0f - MIN(p_age, BURN_YEARS) / (BURN_YEARS * 1.02f); };
	for (int z = 0; z < R; z++) {
		const real_t gz = ((z + 0.5) * texel) / 2.0;
		for (int x = 0; x < R; x++) {
			const real_t gx = ((x + 0.5) * texel) / 2.0;
			float g = 0.0f;
			if (stand_any) {
				bilerp(stand_rooting, gx, gz, g);
			}
			float b = 0.0f;
			float turned = 0.0f;
			if (stand_any_burn) {
				// The four corners' burn values, not their ages (an unburnt corner is 0, not an age of -1).
				const int ix = MIN(int(gx), G - 2);
				const int iz = MIN(int(gz), G - 2);
				const float fx = float(gx - ix), fz = float(gz - iz);
				const float b0 = Math::lerp(burn_v(stand_burn[iz * G + ix]), burn_v(stand_burn[iz * G + ix + 1]), fx);
				const float b1 = Math::lerp(burn_v(stand_burn[(iz + 1) * G + ix]), burn_v(stand_burn[(iz + 1) * G + ix + 1]), fx);
				b = Math::lerp(b0, b1, fz);
			}
			if (marks) {
				// Disturbed soil reads as fresh turned soil (the rooting look), scorch as char.
				const Vector3 lp = stand_inv.xform(Vector3(origin.x + (x + 0.5) * texel, 0.0, origin.y + (z + 0.5) * texel));
				const Vector2 m = _marks_at_local((lp.x - this->origin.x) / spacing, (lp.z - this->origin.y) / spacing);
				g = MAX(g, float(m.x));
				b = MAX(b, float(m.y));
				turned = float(m.x);
			}
			const int i = (z * R + x) * 4;
			w[i] = stand_any ? stand_trail[z * R + x] : 0;
			w[i + 1] = uint8_t(CLAMP(g * 255.0f, 0.0f, 255.0f));
			w[i + 2] = uint8_t(CLAMP(b * 255.0f + 0.5f, 0.0f, 255.0f));
			w[i + 3] = uint8_t(CLAMP(turned * 255.0f + 0.5f, 0.0f, 255.0f));
		}
	}
	if (marks) {
		heights_lock.read_unlock();
	}
	Ref<Image> img = Image::create_from_data(R, R, false, Image::FORMAT_RGBA8, data);
	if (stand_texture.is_valid() && stand_texture->get_width() == R && stand_texture->get_format() == Image::FORMAT_RGBA8) {
		stand_texture->update(img);
	} else {
		stand_texture = ImageTexture::create_from_image(img);
	}
	RenderingServer *rs = RenderingServer::get_singleton();
	rs->global_shader_parameter_set("terrain_stand_map", stand_texture->get_rid());
	rs->global_shader_parameter_set("terrain_stand_rect", Vector4(origin.x, origin.y, STAND_SIZE, STAND_SIZE));
	stand_published = true;
}

// The stand's trails and rooting into stand_trail (bytes, STAND_RES square) and stand_rooting (2 m grid); true if any.
bool Landscape3D::_raster_stand(WorldStand *st, const Vector2 &origin, real_t texel) {
	const int R = STAND_RES;
	const bool scripted = st->get_script_instance() != nullptr;
	LocalVector<uint8_t> &trail = stand_trail;
	bool any = false;
	auto wear = [](float p_passes) { return 1.0f - Math::exp(-MAX(p_passes, 0.0f) / 300.0f); };
	if (scripted) {
		// A script stand answers per point only: sampled at 1 m, spread over the texels.
		const int C = int(STAND_SIZE);
		for (int z = 0; z < C; z++) {
			for (int x = 0; x < C; x++) {
				const Vector2 t = st->trail_at(Vector3(origin.x + x + 0.5, 0.0, origin.y + z + 0.5));
				const float v = t.y * wear(t.x);
				if (v <= 0.0f) {
					continue;
				}
				any = true;
				const uint8_t b = uint8_t(CLAMP(v * 255.0f, 0.0f, 255.0f));
				for (int dz = 0; dz < 2; dz++) {
					for (int dx = 0; dx < 2; dx++) {
						trail[(z * 2 + dz) * R + x * 2 + dx] = b;
					}
				}
			}
		}
	} else {
		const Array trails = st->get_trails();
		for (int t = 0; t < trails.size(); t++) {
			const Dictionary d = trails[t];
			LocalVector<Vector2> pts;
			const Variant pv = d.get("points", Variant());
			if (pv.get_type() == Variant::PACKED_VECTOR3_ARRAY) {
				for (const Vector3 &q : PackedVector3Array(pv)) {
					pts.push_back(Vector2(q.x, q.z));
				}
			} else if (pv.get_type() == Variant::PACKED_VECTOR2_ARRAY) {
				for (const Vector2 &q : PackedVector2Array(pv)) {
					pts.push_back(q);
				}
			}
			const float hw = 0.5f * MAX(float(d.get("width", 0.6f)), 0.05f);
			const float w = wear(float(d.has("passes") ? d["passes"] : d.get("passes_per_year", 0.0f)));
			if (w <= 0.0f) {
				continue;
			}
			for (uint32_t i = 0; i + 1 < pts.size(); i++) {
				const Vector2 a = pts[i], b = pts[i + 1];
				const int x0 = MAX(0, int(Math::floor((MIN(a.x, b.x) - hw - origin.x) / texel))), x1 = MIN(R - 1, int(Math::ceil((MAX(a.x, b.x) + hw - origin.x) / texel)));
				const int z0 = MAX(0, int(Math::floor((MIN(a.y, b.y) - hw - origin.y) / texel))), z1 = MIN(R - 1, int(Math::ceil((MAX(a.y, b.y) + hw - origin.y) / texel)));
				for (int z = z0; z <= z1; z++) {
					for (int x = x0; x <= x1; x++) {
						const Vector2 p(origin.x + (x + 0.5) * texel, origin.y + (z + 0.5) * texel);
						const float dist = p.distance_to(Geometry2D::get_closest_point_to_segment(p, a, b));
						if (dist > hw) {
							continue;
						}
						const float v = (1.0f - Math::smoothstep(0.5f * hw, hw, dist)) * w;
						const uint8_t bv = uint8_t(CLAMP(v * 255.0f, 0.0f, 255.0f));
						if (bv > trail[z * R + x]) {
							trail[z * R + x] = bv;
							any = true;
						}
					}
				}
			}
		}
	}
	// Rooting: sampled every 2 m (the discs are metres across), bilinear over the texels.
	const int G = int(STAND_SIZE / 2.0) + 1;
	LocalVector<float> &fresh = stand_rooting;
	bool any_rooting = false;
	for (int z = 0; z < G; z++) {
		for (int x = 0; x < G; x++) {
			const float age = st->rooting_age_at(Vector3(origin.x + x * 2.0, 0.0, origin.y + z * 2.0));
			const float f = age < 0.0f ? 0.0f : 1.0f - Math::smoothstep(0.25f, 2.0f, age);
			fresh[z * G + x] = f;
			any_rooting = any_rooting || f > 0.0f;
		}
	}
	return any || any_rooting;
}

void Landscape3D::_unpublish_stand_map() {
	if (stand_published) {
		RenderingServer::get_singleton()->global_shader_parameter_set("terrain_stand_rect", Vector4());
		stand_published = false;
	}
}

void Landscape3D::_clear_stand_map() {
	_unpublish_stand_map();
	stand_origin = Vector2(1e30, 1e30);
	stand_generation = UINT64_MAX;
	stand_id = ObjectID();
	stand_fire = false;
	stand_burn_generation = UINT64_MAX;
	stand_burn.clear();
	stand_any = false;
	stand_any_burn = false;
}

// The drawn ground over the heightfield at a point's xz (landscape space): x metres up, y the relief's share. Cliff and
// bank relief push a surface point out along the slope's horizontal normal m by d, so at a fixed xz the surface stands
// d tan(slope) higher (outward is downhill). The full field: the stitch weight on sides next to coarser chunks and the
// finest-chunk-only drawing are left out (both are under a pixel by design).
Vector2 Landscape3D::_relief_at_local(const Vector3 &p, bool p_steps, Vector3 *r_drawn, real_t *r_drawn_tan, Vector3 *r_drawn_dir, Vector2 *r_limits) const {
	if (r_drawn_tan) {
		*r_drawn_tan = 0.0;
	}
	if (!_has_heights() || (cliff_relief <= 0.0 && bank_relief <= 0.0 && terracette_relief <= 0.0)) {
		return Vector2(0.0, 0.0);
	}
	const real_t fx = (p.x - origin.x) / spacing, fz = (p.z - origin.y) / spacing;
	if (fx < 0.0 || fz < 0.0 || fx > real_t(gw - 1) || fz > real_t(gh - 1)) {
		return Vector2(NAN, 0.0);
	}
	const Vector3 n = _normal_at(fx, fz);
	const real_t ml = Vector2(n.x, n.z).length();
	if (ml < 1e-4f || n.y < 1e-3f) {
		return Vector2(0.0, 0.0);
	}
	const int ix = int(Math::floor(fx)), iz = int(Math::floor(fz));
	const real_t u = fx - ix, v = fz - iz;
	const real_t h = Math::lerp(Math::lerp(real_t(_h(ix, iz)), real_t(_h(ix + 1, iz)), u), Math::lerp(real_t(_h(ix, iz + 1)), real_t(_h(ix + 1, iz + 1)), u), v);
	// The terracettes' steps as the near ground draws them (half a metre's filter, twice the near patch's grid).
	real_t tc_share = p_steps ? terracette_relief : real_t(0.0);
	if (tc_share > 0.0) {
		// On open soil only, as TerrainMaterial3D's (WorldContracts::terracette_soil_share).
		const TerrainGenerator3D *gen = _stream_generator();
		if (gen) {
			tc_share *= WorldContracts::terracette_soil_share(gen->get_material_geology_at(Vector3(p.x, h, p.z)));
		}
		// None on soil an edit turned over, as the material's (tm_unturned).
		tc_share *= 1.0 - Math::smoothstep(real_t(0.0), real_t(0.5), _marks_at_local(fx, fz).x);
	}
	const real_t tc = p_steps ? real_t(WorldContracts::terracette_step(Vector3(p.x, h, p.z), Vector2(-n.x, -n.z) / n.y, 0.5f, float(tc_share)).x) : real_t(0.0);
	const Vector2 w = _relief_weights_at(fx, fz);
	if (w.x <= 0.0 && w.y <= 0.0) {
		return Vector2(tc, 0.0);
	}
	const real_t fold = _relief_fold_scale(fx, fz);
	const Vector3 q(p.x, h, p.z);
	real_t d = 0.0;
	if (w.x > 0.0 && cliff_relief > 0.0) {
		const real_t tn = ml / MAX(n.y, real_t(1e-3));
		const real_t limit = _cliff_scale_limit(q, tn);
		const real_t k = MIN(cliff_relief * w.x * fold, limit); // _cliff_scale
		if (r_limits) {
			r_limits->x = limit;
		}
		d += k * _cliff_offset(q, cliff_relief * tn, cliff_relief, false);
		d += cliff_relief * w.x * fold * _joint_offset(q, cliff_relief * tn);
	}
	if (w.y > 0.0 && bank_relief > 0.0) {
		const real_t limit = _bank_scale_limit(q, ml / MAX(n.y, real_t(1e-3)));
		d += MIN(bank_relief * w.y * fold, limit) * _bank_offset(q); // _bank_scale
		if (r_limits) {
			r_limits->y = limit;
		}
	}
	if (r_drawn && r_drawn_tan) {
		*r_drawn = q + Vector3(n.x / ml, 0.0, n.z / ml) * d;
		*r_drawn_tan = ml / n.y;
		if (r_drawn_dir) {
			*r_drawn_dir = Vector3(n.x / ml, 0.0, n.z / ml);
		}
	}
	return Vector2(d * ml / n.y + tc, MIN(w.x + w.y, real_t(1.0)));
}

Vector2 Landscape3D::contract_relief_at(const Vector3 &p_position, bool p_steps, bool p_recess) const {
	return _relief_at_global(p_position, p_steps, p_recess, nullptr);
}

Vector2 Landscape3D::contract_relief_and_limits_at(const Vector3 &p_position, Vector2 &r_limits) const {
	r_limits = Vector2();
	return _relief_at_global(p_position, true, true, &r_limits);
}

Vector2 Landscape3D::_relief_at_global(const Vector3 &p_position, bool p_steps, bool p_recess, Vector2 *r_limits) const {
	const Transform3D xf = is_inside_tree() ? get_global_transform() : Transform3D();
	Vector3 drawn, dir;
	real_t tn = 0.0;
	Vector2 r;
	{
		RWLockRead hl(heights_lock);
		const Vector3 lp = xf.affine_inverse().xform(p_position);
		r = _relief_at_local(lp, p_steps, &drawn, &tn, &dir, r_limits);
		// The run-time edits (docs/ideas/landscape-runtime-edits.md): placers set what they lay at the source's
		// heightfield plus this, so they stand on the edited ground.
		if (has_edits.load() && Math::is_finite(r.x)) {
			r.x += _edit_at_local((lp.x - origin.x) / spacing, (lp.z - origin.y) / spacing);
		}
	}
	// The cliff kit's recess, asked outside the lock (its producer fits its pillars to the unrecessed face through
	// this same contract): the drawn face steps back by the recess offset (along the pillar's normal, as the mesh
	// does), so at a fixed xz it stands that offset's share along the face's own horizontal normal times tan lower.
	if (p_recess && tn > 0.0 && Math::is_finite(r.x) && WorldContracts::ground()->has_recess()) {
		const Vector4 rv = WorldContracts::ground()->recess_vector_at(xf.xform(drawn));
		if (rv.w > 0.0f) {
			const Vector3 off = xf.basis.inverse().xform(Vector3(rv.x, rv.y, rv.z));
			r.x -= MAX(-off.dot(dir), real_t(0.0)) * tn;
		}
	}
	return r;
}

float Landscape3D::contract_cliff_share_at(const Vector3 &p_position) const {
	const Transform3D xf = is_inside_tree() ? get_global_transform() : Transform3D();
	RWLockRead hl(heights_lock);
	if (!_has_heights()) {
		return 0.0f;
	}
	const Vector3 p = xf.affine_inverse().xform(p_position);
	const real_t fx = (p.x - origin.x) / spacing, fz = (p.z - origin.y) / spacing;
	if (fx < 0.0 || fz < 0.0 || fx > real_t(gw - 1) || fz > real_t(gh - 1)) {
		return NAN;
	}
	return cliff_relief > 0.0 ? (float)_relief_weights_at(fx, fz).x : 0.0f;
}

// What contract_relief_at reads besides the stored properties: the placement, the grid and its heights as read so far.
void Landscape3D::contract_relief_state(void (*p_add)(void *p_user, const void *p_data, size_t p_size), void *p_user) const {
	RWLockRead hl(heights_lock);
	const Transform3D xf = is_inside_tree() ? get_global_transform() : Transform3D();
	p_add(p_user, &xf, sizeof(xf));
	const real_t grid[] = { origin.x, origin.y, spacing, cliff_relief, bank_relief, terracette_relief };
	p_add(p_user, grid, sizeof(grid));
	const int32_t dims[] = { gw, gh };
	p_add(p_user, dims, sizeof(dims));
	// The run-time edits (relief_at carries them).
	if (has_edits.load()) {
		const uint64_t eh = const_cast<Landscape3D *>(this)->_edit_hash();
		p_add(p_user, &eh, sizeof(eh));
	}
	// Streamed from a generator: the heights are its heights at the grid's points, so its result stands for them
	// (hashing the 4 m grid and pages of a large world took seconds after each touch-up).
	if (const TerrainGenerator3D *sg = _stream_generator()) {
		if (sg->has_result()) {
			const int32_t streamed[] = { 1, vw, vh };
			p_add(p_user, streamed, sizeof(streamed));
			const CharString result = sg->get_result_key().utf8();
			p_add(p_user, result.get_data(), result.length());
			return;
		}
	}
	p_add(p_user, heights.ptr(), sizeof(float) * heights.size());
	if (paged) {
		p_add(p_user, coarse.ptr(), sizeof(float) * coarse.size());
		for (uint32_t i = 0; i < chunks.size(); i++) {
			if (!chunks[i].page.is_empty()) {
				p_add(p_user, &i, sizeof(i));
				p_add(p_user, chunks[i].page.ptr(), sizeof(float) * chunks[i].page.size());
			}
		}
	}
}

uint64_t Landscape3D::_relief_gens() const {
	uint64_t gens = 0;
	for (uint32_t i = 0; i < chunks.size(); i++) {
		gens += uint64_t(chunks[i].gen) * (i + 1);
	}
	return gens;
}

// The texel rows and columns [r_x0, r_x1) x [r_z0, r_z1) of an p_res square map at p_org (p_size across) that p_area
// (landscape space) touches; the whole map when p_area is empty.
static void ls_map_span(const Rect2 &p_area, const Vector2 &p_org, real_t p_size, int p_res, int &r_x0, int &r_x1, int &r_z0, int &r_z1) {
	r_x0 = 0;
	r_z0 = 0;
	r_x1 = p_res;
	r_z1 = p_res;
	if (!p_area.has_area()) {
		return;
	}
	const real_t texel = p_size / real_t(p_res);
	r_x0 = CLAMP(int(Math::floor((p_area.position.x - p_org.x) / texel)), 0, p_res);
	r_z0 = CLAMP(int(Math::floor((p_area.position.y - p_org.y) / texel)), 0, p_res);
	r_x1 = CLAMP(int(Math::ceil((p_area.get_end().x - p_org.x) / texel)) + 1, 0, p_res);
	r_z1 = CLAMP(int(Math::ceil((p_area.get_end().y - p_org.y) / texel)) + 1, 0, p_res);
}

// What to draw of an p_res square map whose origin moved by p_move texels: the rows and columns it came onto, and the
// texels p_dirty (landscape space, may be empty) touches; the whole map when nothing of it can be kept.
static LocalVector<Rect2i> ls_map_redraw(bool p_keep, const Vector2i &p_move, const Rect2 &p_dirty, const Vector2 &p_org, real_t p_size, int p_res) {
	LocalVector<Rect2i> out;
	const Vector2i m = p_move.abs();
	if (!p_keep || m.x >= p_res || m.y >= p_res) {
		out.push_back(Rect2i(0, 0, p_res, p_res));
		return out;
	}
	if (m.y > 0) {
		out.push_back(Rect2i(0, p_move.y > 0 ? p_res - m.y : 0, p_res, m.y));
	}
	if (m.x > 0) {
		out.push_back(Rect2i(p_move.x > 0 ? p_res - m.x : 0, p_move.y > 0 ? 0 : m.y, m.x, p_res - m.y));
	}
	if (p_dirty.has_area()) {
		int x0, x1, z0, z1;
		ls_map_span(p_dirty, p_org, p_size, p_res, x0, x1, z0, z1);
		if (x1 > x0 && z1 > z0) {
			out.push_back(Rect2i(x0, z0, x1 - x0, z1 - z0));
		}
	}
	return out;
}

// Moves the texels an p_res square map keeps when its origin moves by p_move texels; the others hold old values.
static void ls_map_shift(uint8_t *p_data, int p_texel_bytes, int p_res, const Vector2i &p_move) {
	const Vector2i m = p_move.abs();
	if (p_move == Vector2i() || m.x >= p_res || m.y >= p_res) {
		return;
	}
	const size_t pitch = size_t(p_res) * p_texel_bytes;
	const size_t bytes = size_t(p_res - m.x) * p_texel_bytes;
	for (int i = 0; i < p_res - m.y; i++) {
		// From the side the rows move to, so none is overwritten before it has moved.
		const int z = p_move.y >= 0 ? i : p_res - 1 - i;
		memmove(p_data + z * pitch + MAX(-p_move.x, 0) * p_texel_bytes, p_data + (z + p_move.y) * pitch + MAX(p_move.x, 0) * p_texel_bytes, bytes);
	}
}

// A texel of the relief map: the relief's height and its share, half floats.
void Landscape3D::_relief_texel(const Vector2 &p_origin, int p_x, int p_z, uint16_t *r_texel) const {
	// Without the terracettes' steps: a 3 m step pattern sampled at texel centres aliases, and placers on the
	// GPU add the steps at their own roots (wc_terracette_step).
	const real_t texel = RELIEF_SIZE / real_t(RELIEF_RES);
	const Vector3 lp(p_origin.x + (p_x + 0.5) * texel, 0.0, p_origin.y + (p_z + 0.5) * texel);
	Vector2 r = _relief_at_local(lp, false);
	if (Math::is_nan(r.x)) {
		r = Vector2(0.0, 0.0);
	} else if (has_edits.load()) {
		r.x += _edit_at_local((lp.x - origin.x) / spacing, (lp.z - origin.y) / spacing); // as relief_at
	}
	r_texel[0] = Math::make_half_float(float(r.x));
	r_texel[1] = Math::make_half_float(float(r.y));
}

// The camera came a step on and nothing else changed: some of the rows and columns the map comes onto each frame, the
// map in use left as it is. In one frame they made a hitch at every step of a walk. True once the map has moved.
bool Landscape3D::_relief_step(const Vector2 &p_origin, const Vector2i &p_move, uint64_t p_key, const Vector2 &p_camera) {
	const int R = RELIEF_RES;
	const bool first = relief_next_origin != p_origin || relief_next_key != p_key;
	if (first) {
		relief_next_origin = p_origin;
		relief_next_key = p_key;
		relief_next_areas = ls_map_redraw(true, p_move, Rect2(), p_origin, RELIEF_SIZE, R);
		relief_next_done = 0;
	}
	int total = 0;
	for (const Rect2i &area : relief_next_areas) {
		total += area.get_area();
	}
	relief_next.resize(total * 2);
	// Whole by the time the camera is half way to the next step, however fast it goes.
	const Vector2 way = (p_origin - relief_origin) / RELIEF_STEP;
	const Vector2 gone = (p_camera - relief_origin - Vector2(RELIEF_SIZE, RELIEF_SIZE) * 0.5) / RELIEF_STEP;
	const real_t part = CLAMP(2.0 * (MAX(gone.x * way.x, gone.y * way.y) - 0.5), 0.0, 1.0);
	const int from = relief_next_done;
	const int to = CLAMP(MAX(from + RELIEF_FRAME_TEXELS, int(Math::ceil(part * total))), 0, total);
	constexpr int RUN = 32;
	TerrainClimate::parallel_for((to - from + RUN - 1) / RUN, [&](int k) {
		const int end = MIN(from + (k + 1) * RUN, to);
		for (int i = from + k * RUN; i < end; i++) {
			int at = i;
			uint32_t a = 0;
			while (at >= relief_next_areas[a].get_area()) {
				at -= relief_next_areas[a].get_area();
				a++;
			}
			const Rect2i &area = relief_next_areas[a];
			_relief_texel(p_origin, area.position.x + at % area.size.x, area.position.y + at / area.size.x, &relief_next[i * 2]);
		}
	});
	relief_next_done = to;
	if (first) {
		_update_cliff_map(p_origin + Vector2(RELIEF_SIZE, RELIEF_SIZE) * 0.5, true, Rect2());
	}
	if (to < total) {
		return false;
	}
	ls_map_shift(relief_data.ptrw(), 4, R, p_move);
	uint16_t *w = reinterpret_cast<uint16_t *>(relief_data.ptrw());
	const uint16_t *r = relief_next.ptr();
	for (const Rect2i &area : relief_next_areas) {
		for (int z = area.position.y; z < area.get_end().y; z++) {
			memcpy(w + (z * R + area.position.x) * 2, r, area.size.x * 2 * sizeof(uint16_t));
			r += area.size.x * 2;
		}
	}
	relief_origin = p_origin;
	relief_next_origin = Vector2(1e30, 1e30);
	return true;
}

void Landscape3D::_update_relief_map(const Vector3 &p_camera) {
	if (!_has_heights() || (cliff_relief <= 0.0 && bank_relief <= 0.0 && !has_edits.load())) {
		_clear_relief_map();
		_clear_cliff_map();
		return;
	}
	// Landscape space is world space for the map (as for the stand map).
	const real_t step = RELIEF_STEP;
	const Vector2 org = Vector2(Math::round(p_camera.x / step) * step, Math::round(p_camera.z / step) * step) - Vector2(RELIEF_SIZE, RELIEF_SIZE) * 0.5;
	// Rebuilt when the camera moves a step, the relief settings change or any chunk's heights change (their gen).
	const uint64_t gens = _relief_gens();
	auto key_for = [&](uint64_t p_gens) {
		uint64_t place = hash_murmur3_one_double(spacing, hash_murmur3_one_double(origin.x, hash_murmur3_one_double(origin.y)));
		place = hash_murmur3_one_64(uint64_t(gw) * 73856093u ^ uint64_t(gh), place);
		return hash_murmur3_one_64(place, hash_murmur3_one_double(cliff_relief, hash_murmur3_one_double(bank_relief, hash_murmur3_one_64(p_gens))));
	};
	const uint64_t key = key_for(gens);
	if (org == relief_origin && key == relief_key) {
		return;
	}
	const int R = RELIEF_RES;
	// Only what the camera's step brings in, and a touch-up's area, when nothing else changed since the maps were drawn:
	// a texel depends on its own place alone (the geometry clipmaps' update, Losasso and Hoppe 2004). The relief reads
	// the ground a few texels round each one, the cliff map's feet walk up to 64 m down the fall line.
	const bool touched = gens != relief_gens;
	const bool keep = relief_key == key_for(relief_gens) && relief_data.size() == R * R * 4 && (!touched || (relief_dirty.has_area() && gens == relief_dirty_gens));
	const Rect2 dirty = keep && touched ? relief_dirty : Rect2();
	const Vector2i move = keep ? Vector2i(((org - relief_origin) * (real_t(R) / RELIEF_SIZE)).round()) : Vector2i();
	const Vector2 stepped = (org - relief_origin).abs();
	if (keep && !touched && stepped.x <= step && stepped.y <= step) {
		if (!_relief_step(org, move, key, Vector2(p_camera.x, p_camera.z))) {
			return;
		}
		perf_feature_add(PERF_RELIEF_MOVES, 1);
		perf_feature_add(PERF_RELIEF_MOVES_SPREAD, 1);
	} else {
		perf_feature_add(PERF_RELIEF_MOVES, 1);
		relief_dirty = Rect2();
		relief_origin = org;
		relief_key = key;
		relief_gens = gens;
		relief_next_origin = Vector2(1e30, 1e30);
		_update_cliff_map(org + Vector2(RELIEF_SIZE, RELIEF_SIZE) * 0.5, keep, dirty.has_area() ? dirty.grow(64.0 + 2.0 * spacing) : Rect2());
		if (relief_data.size() != R * R * 4) {
			relief_data.resize(R * R * 4);
			memset(relief_data.ptrw(), 0, relief_data.size());
		}
		ls_map_shift(relief_data.ptrw(), 4, R, move);
		for (const Rect2i &area : ls_map_redraw(keep, move, dirty.has_area() ? dirty.grow(4.0 * spacing) : Rect2(), org, RELIEF_SIZE, R)) {
			uint16_t *w = reinterpret_cast<uint16_t *>(relief_data.ptrw());
			TerrainClimate::parallel_for(area.size.y, [&](int k) {
				const int z = area.position.y + k;
				for (int x = area.position.x; x < area.get_end().x; x++) {
					_relief_texel(org, x, z, &w[(z * R + x) * 2]);
				}
			});
		}
	}
	bool any = false;
	{
		const uint16_t *w = reinterpret_cast<const uint16_t *>(relief_data.ptr());
		for (int i = 0; i < R * R && !any; i++) {
			any = ((w[i * 2 + 1] & 0x7fff) != 0 && !(w[i * 2 + 1] & 0x8000)) || (w[i * 2] & 0x7fff) != 0;
		}
	}
	if (!any) {
		_unpublish_relief_map(); // the texels stay, for the next step
		return;
	}
	Ref<Image> img = Image::create_from_data(R, R, false, Image::FORMAT_RGH, relief_data);
	if (relief_texture.is_valid() && relief_texture->get_width() == R) {
		relief_texture->update(img);
	} else {
		relief_texture = ImageTexture::create_from_image(img);
	}
	RenderingServer *rs = RenderingServer::get_singleton();
	rs->global_shader_parameter_set("terrain_relief_map", relief_texture->get_rid());
	rs->global_shader_parameter_set("terrain_relief_rect", Vector4(org.x, org.y, RELIEF_SIZE, RELIEF_SIZE));
	relief_published = true;
}

// The cliff relief's share (Landscape3D::_relief_weights' x, as the meshes weight it) at CLIFF_MAP_SIZE / CLIFF_MAP_RES
// texels: only the heightfield's normal per texel, no relief offsets, so a square four times the relief map's width
// costs about a quarter of it.
void Landscape3D::_update_cliff_map(const Vector2 &p_center, bool p_keep, const Rect2 &p_dirty) {
	if (cliff_relief <= 0.0) {
		_clear_cliff_map();
		return;
	}
	const int R = CLIFF_MAP_RES;
	const real_t texel = CLIFF_MAP_SIZE / real_t(R);
	const Vector2 org = p_center - Vector2(CLIFF_MAP_SIZE, CLIFF_MAP_SIZE) * 0.5;
	const bool keep = p_keep && cliff_data.size() == R * R && cliff_foot.size() == R * R;
	const Vector2i move = keep ? Vector2i(((org - cliff_org) / texel).round()) : Vector2i();
	if (!keep) {
		cliff_data.resize(R * R);
		cliff_foot.resize(R * R);
	}
	cliff_org = org;
	ls_map_shift(cliff_data.ptrw(), 1, R, move);
	ls_map_shift(reinterpret_cast<uint8_t *>(cliff_foot.ptrw()), sizeof(float), R, move);
	uint8_t *w = cliff_data.ptrw();
	// The foot under each wall texel: down the heightfield's fall line from it until the ground eases under 40 degrees
	// (the talus or the floor), up to 64 m out; off the walls the ground's own height.
	float *fw = cliff_foot.ptrw();
	auto h_at = [&](real_t p_x, real_t p_z) {
		const int ix = int(Math::floor(p_x)), iz = int(Math::floor(p_z));
		const real_t u = p_x - ix, v = p_z - iz;
		return Math::lerp(Math::lerp(real_t(_h(ix, iz)), real_t(_h(ix + 1, iz)), u), Math::lerp(real_t(_h(ix, iz + 1)), real_t(_h(ix + 1, iz + 1)), u), v);
	};
	const real_t gentle = Math::cos(Math::deg_to_rad(real_t(40.0)));
	const real_t walk = 0.75; // grid cells a step
	for (const Rect2i &area : ls_map_redraw(keep, move, p_dirty, org, CLIFF_MAP_SIZE, R)) {
		TerrainClimate::parallel_for(area.size.y, [&](int k) {
			const int z = area.position.y + k;
			for (int x = area.position.x; x < area.get_end().x; x++) {
				const real_t fx = (org.x + (x + 0.5) * texel - origin.x) / spacing, fz = (org.y + (z + 0.5) * texel - origin.y) / spacing;
				float share = 0.0f;
				float fh = 0.0f;
				if (fx >= 0.0 && fz >= 0.0 && fx <= real_t(gw - 1) && fz <= real_t(gh - 1)) {
					share = CLAMP(float(_relief_weights_at(fx, fz).x), 0.0f, 1.0f);
					fh = float(h_at(fx, fz));
					if (share > 0.0f) {
						real_t qx = fx, qz = fz;
						for (int s = 0; s < int(64.0 / (walk * spacing)); s++) {
							const Vector3 n = _normal_at(qx, qz);
							const real_t ml = Vector2(n.x, n.z).length();
							if (n.y >= gentle || ml < 1e-4f) {
								break;
							}
							qx = CLAMP(qx + n.x / ml * walk, real_t(0.0), real_t(gw - 1));
							qz = CLAMP(qz + n.z / ml * walk, real_t(0.0), real_t(gh - 1));
							fh = MIN(fh, float(h_at(qx, qz)));
						}
					}
				}
				w[z * R + x] = uint8_t(Math::round(share * 255.0f));
				fw[z * R + x] = fh;
			}
		});
	}
	bool any = false;
	for (int i = 0; i < R * R && !any; i++) {
		any = w[i] > 0;
	}
	if (!any) {
		_unpublish_cliff_map(); // the texels stay, for the next step
		return;
	}
	Ref<Image> img = Image::create_from_data(R, R, false, Image::FORMAT_R8, cliff_data);
	if (cliff_map_texture.is_valid() && cliff_map_texture->get_width() == R) {
		cliff_map_texture->update(img);
	} else {
		cliff_map_texture = ImageTexture::create_from_image(img);
	}
	RenderingServer *rs = RenderingServer::get_singleton();
	rs->global_shader_parameter_set("terrain_cliff_map", cliff_map_texture->get_rid());
	Vector<uint8_t> fdata;
	fdata.resize(R * R * sizeof(float));
	memcpy(fdata.ptrw(), cliff_foot.ptr(), R * R * sizeof(float));
	Ref<Image> fimg = Image::create_from_data(R, R, false, Image::FORMAT_RF, fdata);
	fimg->convert(Image::FORMAT_RH); // half floats filter linearly everywhere (32-bit floats need an optional feature)
	if (cliff_foot_texture.is_valid() && cliff_foot_texture->get_width() == R) {
		cliff_foot_texture->update(fimg);
	} else {
		cliff_foot_texture = ImageTexture::create_from_image(fimg);
	}
	rs->global_shader_parameter_set("terrain_cliff_foot_map", cliff_foot_texture->get_rid());
	rs->global_shader_parameter_set("terrain_cliff_rect", Vector4(org.x, org.y, CLIFF_MAP_SIZE, CLIFF_MAP_SIZE));
	cliff_map_published = true;
}

void Landscape3D::_unpublish_cliff_map() {
	if (cliff_map_published) {
		RenderingServer::get_singleton()->global_shader_parameter_set("terrain_cliff_rect", Vector4());
		cliff_map_published = false;
	}
}

void Landscape3D::_clear_cliff_map() {
	_unpublish_cliff_map();
	cliff_org = Vector2(1e30, 1e30);
	cliff_data.clear();
	cliff_foot.clear();
}

void Landscape3D::_unpublish_relief_map() {
	if (relief_published) {
		RenderingServer::get_singleton()->global_shader_parameter_set("terrain_relief_rect", Vector4());
		relief_published = false;
	}
}

Array Landscape3D::_get_relief_maps() const {
	Array maps;
	maps.push_back(relief_origin);
	maps.push_back(relief_data);
	maps.push_back(cliff_org);
	maps.push_back(cliff_data);
	maps.push_back(cliff_foot);
	return maps;
}

void Landscape3D::_clear_relief_map() {
	_unpublish_relief_map();
	relief_origin = Vector2(1e30, 1e30);
	relief_key = 0;
	relief_data.clear();
	relief_dirty = Rect2();
}

void Landscape3D::_publish_cliff_relief(bool p_clear) {
	const Vector4 v = p_clear || !_has_heights() ? Vector4() : Vector4(cliff_relief, spacing, origin.x, origin.y);
	// .zw: the drawing camera's pixels per metre at distance 1 (anywhere, orthogonal: w 1), for the material's
	// distance fade of the relief in its vertex stage (the shadow passes draw from the light, not the camera).
	const Vector4 b = p_clear || !_has_heights() ? Vector4() : Vector4(bank_relief, terracette_relief, view_k, view_ortho ? 1.0 : 0.0);
	if (b != bank_published) {
		bank_published = b;
		last_bank_relief = b;
		RenderingServer::get_singleton()->global_shader_parameter_set("terrain_bank_relief", b);
	}
	if (v == cliff_published) {
		return;
	}
	cliff_published = v;
	last_cliff_relief = v;
	RenderingServer::get_singleton()->global_shader_parameter_set("terrain_cliff_relief", v);
}

void Landscape3D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_WORLD: {
			_create_instances();
			_auto_connect();
			{
				MutexLock rl(edit_registry_mutex);
				if (!edit_registry.has(this)) {
					edit_registry.push_back(this);
				}
			}
			if (!exclusion_registered) {
				WorldExclusion3D::register_source(this);
				exclusion_registered = true;
			}
			if (!relief_registered) {
				WorldContracts::register_relief(this);
				relief_registered = true;
				_relief_changed(Rect2());
			}
			{
				const Callable rcb = callable_mp(this, &Landscape3D::_on_recess_changed);
				if (!WorldContracts::ground()->is_connected(SNAME("recess_changed"), rcb)) {
					WorldContracts::ground()->connect(SNAME("recess_changed"), rcb);
				}
			}
			set_process_internal(true);
		} break;
		case NOTIFICATION_EXIT_WORLD: {
			_auto_disconnect();
			{
				MutexLock rl(edit_registry_mutex);
				edit_registry.erase(this);
			}
			if (exclusion_registered) {
				WorldExclusion3D::unregister_source(this);
				exclusion_registered = false;
				if (has_edits.load() && WorldContracts::get_singleton() && edit_points.has_area()) {
					// Its clearings go with it.
					const Vector3 o = get_global_transform().origin;
					const Rect2 r(origin + Vector2(edit_points.position) * spacing + Vector2(o.x, o.z), Vector2(edit_points.size) * spacing);
					WorldContracts::get_singleton()->emit_signal(SNAME("exclusions_changed"), r);
				}
			}
			{
				const Callable rcb = callable_mp(this, &Landscape3D::_on_recess_changed);
				if (WorldContracts::ground()->is_connected(SNAME("recess_changed"), rcb)) {
					WorldContracts::ground()->disconnect(SNAME("recess_changed"), rcb);
				}
			}
			_wait_all();
			_free_instances();
			_free_all_collision();
			_clear_stand_map();
			_clear_relief_map();
			_clear_cliff_map();
			_clear_virtual_texture();
			if (relief_registered) {
				WorldContracts::unregister_relief(this);
				relief_registered = false;
			}
			_publish_cliff_relief(true);
			set_process_internal(false);
		} break;
		case NOTIFICATION_TRANSFORM_CHANGED: {
			_update_transforms();
			if (is_inside_tree()) {
				for (Chunk &c : chunks) {
					if (c.body.is_valid()) {
						PhysicsServer3D::get_singleton()->body_set_state(c.body, PhysicsServer3D::BODY_STATE_TRANSFORM, get_global_transform());
					}
				}
			}
			lods_dirty = true;
		} break;
		case NOTIFICATION_VISIBILITY_CHANGED: {
			for (Chunk &c : chunks) {
				if (c.instance.is_valid()) {
					RS::get_singleton()->instance_set_visible(c.instance, is_visible_in_tree());
				}
				if (c.wall_instance.is_valid()) {
					RS::get_singleton()->instance_set_visible(c.wall_instance, is_visible_in_tree());
				}
			}
			for (const KeyValue<uint32_t, TileDraw> &kv : tile_draws) {
				if (kv.value.instance.is_valid()) {
					RS::get_singleton()->instance_set_visible(kv.value.instance, is_visible_in_tree());
				}
			}
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
			frame++;
			if (chunks.is_empty()) {
				break;
			}
			// Built meshes in, read chunks in (both on the main thread, between worker batches), then a new pick
			// when the view or the heights changed, then the next chunks to read.
			_finish_meshes(false);
			_finish_heights(false);
			// Run-time edits between worker batches; after a few frames of batches the mesh batch is stopped for them.
			if (!edit_queue.is_empty() && (_edits_safe() || ++edit_wait_frames > 2)) {
				_apply_edits();
			}
			// Chunks a touch-up changed are read again before any new meshes: until then the old ones stay drawn, and
			// meshes built from the old heights would only be built again.
			if (!reread_pending.is_empty()) {
				_launch_heights();
			}
			Camera3D *cam = _camera();
			if (mesh_group < 0 && reread_pending.is_empty() && cam && cam->get_viewport()) {
				const Transform3D xf = cam->get_global_transform();
				const Projection pr = cam->get_camera_projection();
				const real_t vp_h = cam->get_viewport()->get_visible_rect().size.y;
				if (_read_lod_quality()) {
					lods_dirty = true;
				}
				bool moved = xf != last_camera;
				if (moved && !lods_dirty && have_camera && pr == last_projection && vp_h == last_viewport_height) {
					// No decision can have changed until the eye has moved pick_slack (rotation never changes one).
					const Transform3D inv = is_inside_tree() ? get_global_transform().affine_inverse() : Transform3D();
					if (inv.xform(xf.origin).distance_to(pick_eye) < pick_slack) {
						moved = false;
						pick_skips++;
					}
				}
				if (lods_dirty || !have_camera || moved || pr != last_projection || vp_h != last_viewport_height) {
					const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
					_pick_lods(xf, pr, vp_h);
					last_update_usec = double(OS::get_singleton()->get_ticks_usec() - t0);
					picks++;
					last_camera = xf;
					last_projection = pr;
					last_viewport_height = vp_h;
					have_camera = true;
					lods_dirty = false;
					_launch_meshes(false);
				}
			}
			if (cam) {
				_update_stand_map(cam->get_global_transform().origin);
				_update_virtual_texture(cam);
				const uint64_t rt0 = OS::get_singleton()->get_ticks_usec();
				_update_relief_map(cam->get_global_transform().origin);
				const double rms = double(OS::get_singleton()->get_ticks_usec() - rt0) / 1000.0;
				if (rms > 1.0) {
					last_relief_msec = rms; // a rebuild (get_stats)
				}
			}
			_publish_cliff_relief();
			_update_collision();
			_launch_heights();
			_finish_miss(false);
			_launch_miss();
			_finish_blocks(false);
			_launch_blocks();
			_finish_tiles();
			_launch_tiles();
			if (paged) {
				// The editor's status bar: the ground still coming in at full detail.
				WorldProgress::set_background("landscape_detail", RTR("Ground detail"), int(block_exact.size()) - blocks_rough, int(block_exact.size()));
			}
			_update_occluder(false);
			if (frame % 60 == 0) {
				_evict(false);
			}
		} break;
	}
}

Landscape3D::Landscape3D() {
	set_notify_transform(true);
}

Landscape3D::~Landscape3D() {
	{
		MutexLock rl(edit_registry_mutex);
		edit_registry.erase(this);
	}
	if (exclusion_registered) {
		WorldExclusion3D::unregister_source(this);
	}
	clear();
}

void Landscape3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_source", "path"), &Landscape3D::set_source);
	ClassDB::bind_method(D_METHOD("get_source"), &Landscape3D::get_source);
	ClassDB::bind_method(D_METHOD("set_height_image", "image"), &Landscape3D::set_height_image);
	ClassDB::bind_method(D_METHOD("get_height_image"), &Landscape3D::get_height_image);
	ClassDB::bind_method(D_METHOD("set_origin", "origin"), &Landscape3D::set_origin);
	ClassDB::bind_method(D_METHOD("get_origin"), &Landscape3D::get_origin);
	ClassDB::bind_method(D_METHOD("set_spacing", "spacing"), &Landscape3D::set_spacing);
	ClassDB::bind_method(D_METHOD("get_spacing"), &Landscape3D::get_spacing);
	ClassDB::bind_method(D_METHOD("set_chunk_quads", "quads"), &Landscape3D::set_chunk_quads);
	ClassDB::bind_method(D_METHOD("get_chunk_quads"), &Landscape3D::get_chunk_quads);
	ClassDB::bind_method(D_METHOD("set_lod_levels", "levels"), &Landscape3D::set_lod_levels);
	ClassDB::bind_method(D_METHOD("get_lod_levels"), &Landscape3D::get_lod_levels);
	ClassDB::bind_method(D_METHOD("set_height_pool_mb", "megabytes"), &Landscape3D::set_height_pool_mb);
	ClassDB::bind_method(D_METHOD("get_height_pool_mb"), &Landscape3D::get_height_pool_mb);
	ClassDB::bind_method(D_METHOD("set_lod_tree", "enable"), &Landscape3D::set_lod_tree);
	ClassDB::bind_method(D_METHOD("set_batch_quads", "quads"), &Landscape3D::set_batch_quads);
	ClassDB::bind_method(D_METHOD("get_batch_quads"), &Landscape3D::get_batch_quads);
	ClassDB::bind_method(D_METHOD("is_lod_tree"), &Landscape3D::is_lod_tree);
	ClassDB::bind_method(D_METHOD("get_drawn_tile_count"), &Landscape3D::get_drawn_tile_count);
	ClassDB::bind_method(D_METHOD("get_drawn_triangles"), &Landscape3D::get_drawn_triangles);
	ClassDB::bind_method(D_METHOD("set_lod_error", "pixels"), &Landscape3D::set_lod_error);
	ClassDB::bind_method(D_METHOD("get_lod_error"), &Landscape3D::get_lod_error);
	ClassDB::bind_method(D_METHOD("set_material", "material"), &Landscape3D::set_material);
	ClassDB::bind_method(D_METHOD("get_material"), &Landscape3D::get_material);
	ClassDB::bind_method(D_METHOD("set_cliff_relief", "metres"), &Landscape3D::set_cliff_relief);
	ClassDB::bind_method(D_METHOD("get_cliff_relief"), &Landscape3D::get_cliff_relief);
	ClassDB::bind_method(D_METHOD("set_bank_relief", "metres"), &Landscape3D::set_bank_relief);
	ClassDB::bind_method(D_METHOD("set_terracette_relief", "share"), &Landscape3D::set_terracette_relief);
	ClassDB::bind_method(D_METHOD("get_terracette_relief"), &Landscape3D::get_terracette_relief);
	ClassDB::bind_method(D_METHOD("get_bank_relief"), &Landscape3D::get_bank_relief);
	ClassDB::bind_method(D_METHOD("get_cliff_point", "global_position"), &Landscape3D::get_cliff_point);
	ClassDB::bind_method(D_METHOD("set_cast_shadows", "enable"), &Landscape3D::set_cast_shadows);
	ClassDB::bind_method(D_METHOD("check_occluder"), &Landscape3D::check_occluder);
	ClassDB::bind_method(D_METHOD("check_pick"), &Landscape3D::check_pick);
	ClassDB::bind_method(D_METHOD("check_pick_fresh"), &Landscape3D::check_pick_fresh);
	ClassDB::bind_method(D_METHOD("set_terrain_occluder", "enable"), &Landscape3D::set_terrain_occluder);
	ClassDB::bind_method(D_METHOD("is_terrain_occluder"), &Landscape3D::is_terrain_occluder);
	ClassDB::bind_method(D_METHOD("set_occluder_cell_chunks", "chunks"), &Landscape3D::set_occluder_cell_chunks);
	ClassDB::bind_method(D_METHOD("get_occluder_cell_chunks"), &Landscape3D::get_occluder_cell_chunks);
	ClassDB::bind_method(D_METHOD("get_occluder_triangles"), &Landscape3D::get_occluder_triangles);
	ClassDB::bind_method(D_METHOD("is_casting_shadows"), &Landscape3D::is_casting_shadows);
	ClassDB::bind_method(D_METHOD("set_camera", "path"), &Landscape3D::set_camera);
	ClassDB::bind_method(D_METHOD("get_camera"), &Landscape3D::get_camera);
	ClassDB::bind_method(D_METHOD("set_stream_heights", "enable"), &Landscape3D::set_stream_heights);
	ClassDB::bind_method(D_METHOD("set_quick_look", "mode"), &Landscape3D::set_quick_look);
	ClassDB::bind_method(D_METHOD("get_quick_look"), &Landscape3D::get_quick_look);
	ClassDB::bind_method(D_METHOD("is_streaming_heights"), &Landscape3D::is_streaming_heights);

	ClassDB::bind_method(D_METHOD("set_collision_enabled", "enable"), &Landscape3D::set_collision_enabled);
	ClassDB::bind_method(D_METHOD("is_collision_enabled"), &Landscape3D::is_collision_enabled);
	ClassDB::bind_method(D_METHOD("set_collision_radius", "radius"), &Landscape3D::set_collision_radius);
	ClassDB::bind_method(D_METHOD("set_collision_relief", "enable"), &Landscape3D::set_collision_relief);
	ClassDB::bind_method(D_METHOD("is_collision_relief"), &Landscape3D::is_collision_relief);
	ClassDB::bind_method(D_METHOD("set_collision_relief_radius", "radius"), &Landscape3D::set_collision_relief_radius);
	ClassDB::bind_method(D_METHOD("get_collision_relief_radius"), &Landscape3D::get_collision_relief_radius);
	ClassDB::bind_method(D_METHOD("get_collision_radius"), &Landscape3D::get_collision_radius);
	ClassDB::bind_method(D_METHOD("set_collision_target", "path"), &Landscape3D::set_collision_target);
	ClassDB::bind_method(D_METHOD("get_collision_target"), &Landscape3D::get_collision_target);
	ClassDB::bind_method(D_METHOD("set_collision_layer", "layer"), &Landscape3D::set_collision_layer);
	ClassDB::bind_method(D_METHOD("get_collision_layer"), &Landscape3D::get_collision_layer);
	ClassDB::bind_method(D_METHOD("set_collision_mask", "mask"), &Landscape3D::set_collision_mask);
	ClassDB::bind_method(D_METHOD("get_collision_mask"), &Landscape3D::get_collision_mask);
	ClassDB::bind_method(D_METHOD("set_physics_material", "material"), &Landscape3D::set_physics_material);
	ClassDB::bind_method(D_METHOD("get_physics_material"), &Landscape3D::get_physics_material);
	ClassDB::bind_method(D_METHOD("update_collision"), &Landscape3D::update_collision);
	ClassDB::bind_method(D_METHOD("has_chunk_collision", "chunk"), &Landscape3D::has_chunk_collision);
	ClassDB::bind_method(D_METHOD("rebuild"), &Landscape3D::rebuild);
	ClassDB::bind_method(D_METHOD("set_auto_rebuild", "enable"), &Landscape3D::set_auto_rebuild);
	ClassDB::bind_method(D_METHOD("is_auto_rebuild"), &Landscape3D::is_auto_rebuild);
	ClassDB::bind_method(D_METHOD("get_rebuild_button"), &Landscape3D::get_rebuild_button);
	ClassDB::bind_method(D_METHOD("clear"), &Landscape3D::clear);
	ClassDB::bind_method(D_METHOD("update_lods", "camera_transform", "projection", "viewport_height"), &Landscape3D::update_lods);
	ClassDB::bind_method(D_METHOD("update_lods_from_camera"), &Landscape3D::update_lods_from_camera);
	ClassDB::bind_method(D_METHOD("load_all_heights"), &Landscape3D::load_all_heights);
	ClassDB::bind_method(D_METHOD("is_fully_loaded"), &Landscape3D::is_fully_loaded);
	ClassDB::bind_method(D_METHOD("is_chunk_loaded", "chunk"), &Landscape3D::is_chunk_loaded);
	ClassDB::bind_method(D_METHOD("get_chunk_grid"), &Landscape3D::get_chunk_grid);
	ClassDB::bind_method(D_METHOD("get_lod_count"), &Landscape3D::get_lod_count);
	ClassDB::bind_method(D_METHOD("get_hole_chunk_count"), &Landscape3D::get_hole_chunk_count);
	ClassDB::bind_method(D_METHOD("get_hole_quad_count"), &Landscape3D::get_hole_quad_count);
	ClassDB::bind_method(D_METHOD("get_chunk_lod", "chunk"), &Landscape3D::get_chunk_lod);
	ClassDB::bind_method(D_METHOD("get_chunk_edge_mask", "chunk"), &Landscape3D::get_chunk_edge_mask);
	ClassDB::bind_method(D_METHOD("get_chunk_lod_error", "chunk", "level"), &Landscape3D::get_chunk_lod_error);
	ClassDB::bind_method(D_METHOD("get_chunk_triangles", "chunk"), &Landscape3D::get_chunk_triangles);
	ClassDB::bind_method(D_METHOD("_get_relief_maps"), &Landscape3D::_get_relief_maps); // for tests
	ClassDB::bind_method(D_METHOD("get_height", "global_position"), &Landscape3D::get_height);
	ClassDB::bind_method(D_METHOD("edit_heights", "rect", "heights", "mode", "weight", "marks", "clear", "clear_above"), &Landscape3D::edit_heights, DEFVAL(EDIT_ADD), DEFVAL(1.0), DEFVAL(Ref<Image>()), DEFVAL(3), DEFVAL(0.05));
	ClassDB::bind_method(D_METHOD("add_crater", "global_position", "radius", "depth", "clear"), &Landscape3D::add_crater, DEFVAL(-1.0), DEFVAL(3));
	ClassDB::bind_method(D_METHOD("flush_edits"), &Landscape3D::flush_edits);
	ClassDB::bind_method(D_METHOD("clear_edits"), &Landscape3D::clear_edits);
	ClassDB::bind_method(D_METHOD("has_height_edits"), &Landscape3D::has_height_edits);
	ClassDB::bind_method(D_METHOD("get_edit_tile_count"), &Landscape3D::get_edit_tile_count);
	ClassDB::bind_method(D_METHOD("get_pending_edit_count"), &Landscape3D::get_pending_edit_count);
	ClassDB::bind_method(D_METHOD("get_edit_offset", "global_position"), &Landscape3D::get_edit_offset);
	ClassDB::bind_method(D_METHOD("get_edit_marks", "global_position"), &Landscape3D::get_edit_marks);
	ClassDB::bind_method(D_METHOD("get_source_height", "global_position"), &Landscape3D::get_source_height);
	ClassDB::bind_method(D_METHOD("set_height_edits", "data"), &Landscape3D::set_height_edits);
	ClassDB::bind_method(D_METHOD("get_height_edits"), &Landscape3D::get_height_edits);
	ClassDB::bind_method(D_METHOD("get_grid_size"), &Landscape3D::get_grid_size);
	ClassDB::bind_method(D_METHOD("set_breaklines", "lines"), &Landscape3D::set_breaklines);
	ClassDB::bind_method(D_METHOD("get_breaklines"), &Landscape3D::get_breaklines);
	ClassDB::bind_method(D_METHOD("set_breakline_levels", "levels"), &Landscape3D::set_breakline_levels);
	ClassDB::bind_method(D_METHOD("get_breakline_levels"), &Landscape3D::get_breakline_levels);
	ClassDB::bind_method(D_METHOD("get_breakline_segment_count"), &Landscape3D::get_breakline_segment_count);
	ClassDB::bind_method(D_METHOD("get_virtual_texture"), &Landscape3D::get_virtual_texture);
	ClassDB::bind_method(D_METHOD("get_aabb"), &Landscape3D::get_aabb);
	ClassDB::bind_method(D_METHOD("get_stats"), &Landscape3D::get_stats);

	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "source", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "Node"), "set_source", "get_source");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "auto_rebuild"), "set_auto_rebuild", "is_auto_rebuild");
	ADD_PROPERTY(PropertyInfo(Variant::CALLABLE, "rebuild_button", PROPERTY_HINT_TOOL_BUTTON, "Rebuild,Reload", PROPERTY_USAGE_EDITOR), "", "get_rebuild_button");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "height_image", PROPERTY_HINT_RESOURCE_TYPE, "Image"), "set_height_image", "get_height_image");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "origin", PROPERTY_HINT_NONE, "suffix:m"), "set_origin", "get_origin");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "spacing", PROPERTY_HINT_RANGE, "0.05,16,0.05,or_greater,suffix:m"), "set_spacing", "get_spacing");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "chunk_quads", PROPERTY_HINT_ENUM, "8:8,16:16,32:32,64:64,128:128,256:256"), "set_chunk_quads", "get_chunk_quads");
	ADD_GROUP("LOD", "lod_");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "lod_levels", PROPERTY_HINT_RANGE, "1,8,1"), "set_lod_levels", "get_lod_levels");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "lod_error", PROPERTY_HINT_RANGE, "0.05,16,0.05,suffix:px"), "set_lod_error", "get_lod_error");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "lod_tree"), "set_lod_tree", "is_lod_tree");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "batch_quads", PROPERTY_HINT_RANGE, "0,256,1"), "set_batch_quads", "get_batch_quads");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "height_pool_mb", PROPERTY_HINT_RANGE, "16,65536,1,or_greater,suffix:MB"), "set_height_pool_mb", "get_height_pool_mb");
	ADD_GROUP("", "");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "material", PROPERTY_HINT_RESOURCE_TYPE, "BaseMaterial3D,ShaderMaterial"), "set_material", "get_material");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "cliff_relief", PROPERTY_HINT_RANGE, "0,2,0.05,or_greater,suffix:m"), "set_cliff_relief", "get_cliff_relief");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "bank_relief", PROPERTY_HINT_RANGE, "0,2,0.05,or_greater,suffix:m"), "set_bank_relief", "get_bank_relief");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "terracette_relief", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_terracette_relief", "get_terracette_relief");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "cast_shadows"), "set_cast_shadows", "is_casting_shadows");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "terrain_occluder"), "set_terrain_occluder", "is_terrain_occluder");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "occluder_cell_chunks", PROPERTY_HINT_RANGE, "1,64,1"), "set_occluder_cell_chunks", "get_occluder_cell_chunks");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "stream_heights"), "set_stream_heights", "is_streaming_heights");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "quick_look", PROPERTY_HINT_ENUM, "Off,In the Editor,Always"), "set_quick_look", "get_quick_look");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "camera", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "Camera3D"), "set_camera", "get_camera");
	ADD_GROUP("Breaklines", "breakline");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "breaklines", PROPERTY_HINT_ARRAY_TYPE, MAKE_RESOURCE_TYPE_HINT("TerrainBreakline")), "set_breaklines", "get_breaklines");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "breakline_levels", PROPERTY_HINT_RANGE, "0,8,1"), "set_breakline_levels", "get_breakline_levels");
	ADD_GROUP("Collision", "collision_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "collision_enabled"), "set_collision_enabled", "is_collision_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "collision_radius", PROPERTY_HINT_RANGE, "0,2048,1,or_greater,suffix:m"), "set_collision_radius", "get_collision_radius");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "collision_relief"), "set_collision_relief", "is_collision_relief");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "collision_relief_radius", PROPERTY_HINT_RANGE, "0,1024,1,or_greater,suffix:m"), "set_collision_relief_radius", "get_collision_relief_radius");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "collision_target", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "Node3D"), "set_collision_target", "get_collision_target");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "collision_layer", PROPERTY_HINT_LAYERS_3D_PHYSICS), "set_collision_layer", "get_collision_layer");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "collision_mask", PROPERTY_HINT_LAYERS_3D_PHYSICS), "set_collision_mask", "get_collision_mask");
	ADD_GROUP("", "");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "physics_material", PROPERTY_HINT_RESOURCE_TYPE, "PhysicsMaterial"), "set_physics_material", "get_physics_material");
	// The run-time edits, saved with the scene (docs/ideas/landscape-runtime-edits.md).
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_BYTE_ARRAY, "height_edits", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_height_edits", "get_height_edits");
	ADD_SIGNAL(MethodInfo("heights_edited", PropertyInfo(Variant::RECT2, "area")));
	BIND_ENUM_CONSTANT(EDIT_ADD);
	BIND_ENUM_CONSTANT(EDIT_SET);
	BIND_ENUM_CONSTANT(EDIT_LOWER);
	BIND_ENUM_CONSTANT(EDIT_RAISE);
}
