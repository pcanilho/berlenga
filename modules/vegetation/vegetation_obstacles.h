/**************************************************************************/
/*  vegetation_obstacles.h                                                */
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

#include "core/math/vector2.h"
#include "core/math/vector2i.h"
#include "core/math/vector4.h"
#include "core/object/object.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "core/variant/variant.h"

// Rocks and other solid things standing on the ground that plants cannot grow through: boulders
// (TerrainGenerator3D.get_boulders()), stones, posts. Each is a disc on the ground, (x, ground y,
// z, radius), radius where the rock meets the soil. A grid of 4 m cells finds the ones near a point.
struct VegetationObstacles {
	static constexpr float CELL = 4.0f;
	LocalVector<Vector4> items;
	HashMap<Vector2i, LocalVector<uint32_t>> grid;
	float max_radius = 0.0f;

	void build(const PackedVector4Array &p_items) {
		items.clear();
		grid.clear();
		max_radius = 0.0f;
		for (int i = 0; i < p_items.size(); i++) {
			const Vector4 o = p_items[i];
			if (o.w <= 0.0f) {
				continue;
			}
			items.push_back(o);
			max_radius = MAX(max_radius, float(o.w));
			const Vector2i c(int(Math::floor(o.x / CELL)), int(Math::floor(o.z / CELL)));
			grid[c].push_back(items.size() - 1);
		}
	}

	// Adds more obstacles to the grid (built or empty).
	void add(const PackedVector4Array &p_items) {
		for (int i = 0; i < p_items.size(); i++) {
			const Vector4 o = p_items[i];
			if (o.w <= 0.0f) {
				continue;
			}
			items.push_back(o);
			max_radius = MAX(max_radius, float(o.w));
			const Vector2i c(int(Math::floor(o.x / CELL)), int(Math::floor(o.z / CELL)));
			grid[c].push_back(items.size() - 1);
		}
	}
	bool is_empty() const { return items.is_empty(); }

	// The distance from a point on the ground to the nearest obstacle's edge (negative inside it),
	// looked for out to p_reach past the edges; p_reach + 1 when none is that near (an edge further
	// than p_reach never counts, so a grid of only the obstacles near the point answers the same). r_away, if
	// given, gets the unit direction from that obstacle's centre to the point.
	float clearance(const Vector2 &p_xz, float p_reach, Vector2 *r_away = nullptr, int *r_index = nullptr) const {
		float best = p_reach + 1.0f;
		if (items.is_empty()) {
			return best;
		}
		const int r = int(Math::ceil((max_radius + p_reach) / CELL));
		const Vector2i c(int(Math::floor(p_xz.x / CELL)), int(Math::floor(p_xz.y / CELL)));
		for (int dz = -r; dz <= r; dz++) {
			for (int dx = -r; dx <= r; dx++) {
				const LocalVector<uint32_t> *bucket = grid.getptr(c + Vector2i(dx, dz));
				if (!bucket) {
					continue;
				}
				for (uint32_t i : *bucket) {
					const Vector4 &o = items[i];
					const Vector2 to(p_xz.x - float(o.x), p_xz.y - float(o.z));
					const float d = to.length() - float(o.w);
					if (d < best && d <= p_reach) {
						best = d;
						if (r_index) {
							*r_index = int(i);
						}
						if (r_away) {
							*r_away = to.length_squared() > 1e-12f ? to.normalized() : Vector2(1.0f, 0.0f);
						}
					}
				}
			}
		}
		return best;
	}

	// The distance from a point to the second-nearest obstacle's edge (another obstacle than the
	// nearest), looked for out to p_reach; p_reach + 1 when there is no second one that near. A
	// point close to two stones lies in a gap between them (PlantSpecies.stone_gap).
	float second_clearance(const Vector2 &p_xz, float p_reach, float *r_first = nullptr) const {
		float first = p_reach + 1.0f;
		float second = p_reach + 1.0f;
		if (r_first) {
			*r_first = first;
		}
		if (items.is_empty()) {
			return second;
		}
		const int r = int(Math::ceil((max_radius + p_reach) / CELL));
		const Vector2i c(int(Math::floor(p_xz.x / CELL)), int(Math::floor(p_xz.y / CELL)));
		for (int dz = -r; dz <= r; dz++) {
			for (int dx = -r; dx <= r; dx++) {
				const LocalVector<uint32_t> *bucket = grid.getptr(c + Vector2i(dx, dz));
				if (!bucket) {
					continue;
				}
				for (uint32_t i : *bucket) {
					const Vector4 &o = items[i];
					const float d = Vector2(p_xz.x - float(o.x), p_xz.y - float(o.z)).length() - float(o.w);
					if (d > p_reach) {
						continue; // Only within the reach: the answer is the same whichever grid holds the rocks.
					}
					if (d < first) {
						second = first;
						first = d;
					} else if (d < second) {
						second = d;
					}
				}
			}
		}
		if (r_first) {
			*r_first = first;
		}
		return second;
	}

	// How sheltered a point at height p_y is by taller items (y their top) within p_reach of it:
	// the steepest angle up to a taller item's edge, as tan (0 open .. 1 at 45 degrees), items
	// towards +Z (the sun's side, opposite the -Z pole) counting fully and those to -Z half.
	float shelter(const Vector2 &p_xz, float p_y, float p_reach) const {
		float best = 0.0f;
		if (items.is_empty()) {
			return best;
		}
		const int r = int(Math::ceil((max_radius + p_reach) / CELL));
		const Vector2i c(int(Math::floor(p_xz.x / CELL)), int(Math::floor(p_xz.y / CELL)));
		for (int dz = -r; dz <= r; dz++) {
			for (int dx = -r; dx <= r; dx++) {
				const LocalVector<uint32_t> *bucket = grid.getptr(c + Vector2i(dx, dz));
				if (!bucket) {
					continue;
				}
				for (uint32_t i : *bucket) {
					const Vector4 &o = items[i];
					const float rise = float(o.y) - p_y;
					if (rise <= 0.05f) {
						continue;
					}
					const Vector2 to(float(o.x) - p_xz.x, float(o.z) - p_xz.y);
					const float len = to.length();
					const float d = len - float(o.w);
					if (d > p_reach) {
						continue;
					}
					const float side = len > 1e-4f ? 0.75f + 0.25f * to.y / len : 1.0f;
					best = MAX(best, CLAMP(side * rise / MAX(d, 0.05f), 0.0f, 1.0f));
				}
			}
		}
		return best;
	}

	// Whether a point lies within p_margin of an obstacle.
	bool blocks(const Vector2 &p_xz, float p_margin) const {
		return !items.is_empty() && clearance(p_xz, p_margin) < p_margin;
	}
};

// The obstacles over one rect, indexed on a dense grid of small cells, for many point tests in it (a grass tile's
// candidate blades): no hashing per point, and each cell lists only the discs that can reach into it. blocks()
// answers exactly as VegetationObstacles::blocks() with the same margin (the same distance, in the same float steps),
// and asks the whole grid for a point outside the rect (never on a worker).
struct VegetationObstaclePatch {
	const VegetationObstacles *source = nullptr;
	Vector2 origin;
	float cell = 1.0f;
	float margin = 0.0f;
	int nx = 0;
	int nz = 0;
	LocalVector<uint32_t> start; // nx * nz + 1 offsets into refs
	LocalVector<Vector4> discs; // the source's, a copy for each cell: a worker reads them while the source grows

	void build(const VegetationObstacles &p_source, const Rect2 &p_rect, float p_margin, float p_cell = 1.0f) {
		source = &p_source;
		origin = p_rect.position;
		cell = p_cell;
		margin = p_margin;
		nx = MAX(int(Math::ceil(p_rect.size.x / cell)), 1);
		nz = MAX(int(Math::ceil(p_rect.size.y / cell)), 1);
		// Two passes over the discs, counting then filling, so a tile makes two arrays and no list per cell.
		start.resize(nx * nz + 1);
		for (uint32_t &v : start) {
			v = 0;
		}
		discs.clear();
		const float reach = p_source.max_radius + p_margin;
		const Vector2i b0(int(Math::floor((p_rect.position.x - reach) / VegetationObstacles::CELL)), int(Math::floor((p_rect.position.y - reach) / VegetationObstacles::CELL)));
		const Vector2i b1(int(Math::floor((p_rect.position.x + p_rect.size.x + reach) / VegetationObstacles::CELL)), int(Math::floor((p_rect.position.y + p_rect.size.y + reach) / VegetationObstacles::CELL)));
		for (int pass = 0; pass < 2; pass++) {
			// Every disc whose centre's bucket can reach the rect, as VegetationObstacles::clearance() looks them up.
			for (int bz = b0.y; bz <= b1.y; bz++) {
				for (int bx = b0.x; bx <= b1.x; bx++) {
					const LocalVector<uint32_t> *bucket = p_source.grid.getptr(Vector2i(bx, bz));
					if (!bucket) {
						continue;
					}
					for (uint32_t i : *bucket) {
						const Vector4 &o = p_source.items[i];
						// The cells the disc, grown by the margin and a little for rounding, can touch.
						const float r = float(o.w) + p_margin + 1e-3f;
						const int cx0 = MAX(int(Math::floor((float(o.x) - r - origin.x) / cell)), 0);
						const int cz0 = MAX(int(Math::floor((float(o.z) - r - origin.y) / cell)), 0);
						const int cx1 = MIN(int(Math::floor((float(o.x) + r - origin.x) / cell)), nx - 1);
						const int cz1 = MIN(int(Math::floor((float(o.z) + r - origin.y) / cell)), nz - 1);
						for (int cz = cz0; cz <= cz1; cz++) {
							for (int cx = cx0; cx <= cx1; cx++) {
								if (pass == 0) {
									start[cz * nx + cx + 1]++; // counts, shifted by one for the prefix sum
								} else {
									discs[start[cz * nx + cx]++] = o; // start[] runs as each cell's write cursor
								}
							}
						}
					}
				}
			}
			if (pass == 0) {
				for (int c = 0; c < nx * nz; c++) {
					start[c + 1] += start[c];
				}
				discs.resize(start[nx * nz]);
			} else {
				// The cursors ended at each cell's end, the next cell's start: shift back by one.
				for (int c = nx * nz; c > 0; c--) {
					start[c] = start[c - 1];
				}
				start[0] = 0;
			}
		}
	}

	bool blocks(const Vector2 &p_xz) const {
		const int cx = int(Math::floor((p_xz.x - origin.x) / cell));
		const int cz = int(Math::floor((p_xz.y - origin.y) / cell));
		if (cx < 0 || cz < 0 || cx >= nx || cz >= nz) {
			return source->blocks(p_xz, margin);
		}
		const int c = cz * nx + cx;
		for (uint32_t k = start[c]; k < start[c + 1]; k++) {
			const Vector4 &o = discs[k];
			const Vector2 to(p_xz.x - float(o.x), p_xz.y - float(o.z));
			const float d = to.length() - float(o.w); // as clearance(): a float, then compared
			if (d < margin) {
				return true;
			}
		}
		return false;
	}
};

// The rocks of a RockField3D (its get_obstacles()) fetched as the plant fields need them, in square chunks, instead
// of one world-wide array: a field asks for the rocks round the tiles it is about to place, once they are ready(),
// on the main thread, and the chunks are kept. A stone belongs to the chunk its centre is in
// (get_obstacles() keeps the stones whose centre is in its rect), so the chunks hold exactly the stones of a
// world-wide query, each once.
struct VegetationRockCache {
	static constexpr float CHUNK = 32.0f;
	HashMap<Vector2i, PackedVector4Array> chunks;
	float max_radius = 0.0f; // The widest stone fetched so far.
	static Vector2i chunk_of(float p_x, float p_z) { return Vector2i(int(Math::floor(p_x / CHUNK)), int(Math::floor(p_z / CHUNK))); }
	void clear() {
		chunks.clear();
		max_radius = 0.0f;
	}
	// The chunks over p_rect not fetched yet, and the rect they span.
	Rect2 missing_in(const Rect2 &p_rect, LocalVector<Vector2i> &r_missing) const {
		const Vector2i c0 = chunk_of(p_rect.position.x, p_rect.position.y);
		const Vector2i c1 = chunk_of(p_rect.get_end().x, p_rect.get_end().y);
		Vector2i lo(INT32_MAX, INT32_MAX), hi(INT32_MIN, INT32_MIN);
		for (int z = c0.y; z <= c1.y; z++) {
			for (int x = c0.x; x <= c1.x; x++) {
				const Vector2i k(x, z);
				if (!chunks.has(k)) {
					r_missing.push_back(k);
					lo = Vector2i(MIN(lo.x, x), MIN(lo.y, z));
					hi = Vector2i(MAX(hi.x, x), MAX(hi.y, z));
				}
			}
		}
		return r_missing.is_empty() ? Rect2() : Rect2(Vector2(lo) * CHUNK, Vector2(hi - lo + Vector2i(1, 1)) * CHUNK);
	}
	// Whether fetch() over p_rect answers without placing stones; if not, the rock field places them on its workers
	// (RockField3D.request_obstacles()) and a later frame asks again.
	bool ready(Object *p_rocks, const Rect2 &p_rect) const {
		if (!p_rocks || !p_rect.has_area()) {
			return true;
		}
		LocalVector<Vector2i> missing;
		const Rect2 span = missing_in(p_rect, missing);
		const StringName request = SNAME("request_obstacles");
		return missing.is_empty() || !p_rocks->has_method(request) || bool(p_rocks->call(request, span));
	}
	// Fetches the chunks over p_rect not fetched yet, with one get_obstacles() call over the rect they span (the
	// rock field places their cells on its workers together). The new stones are appended to r_new when given.
	// True when any chunk was fetched.
	bool fetch(Object *p_rocks, const Rect2 &p_rect, float p_min_size, PackedVector4Array *r_new = nullptr) {
		if (!p_rocks || !p_rect.has_area()) {
			return false;
		}
		LocalVector<Vector2i> missing;
		const Rect2 span = missing_in(p_rect, missing);
		if (missing.is_empty()) {
			return false;
		}
		for (const Vector2i &k : missing) {
			chunks.insert(k, PackedVector4Array());
		}
		const PackedVector4Array got = p_rocks->call(SNAME("get_obstacles"), span, p_min_size);
		HashSet<Vector2i> wanted;
		for (const Vector2i &k : missing) {
			wanted.insert(k);
		}
		for (int i = 0; i < got.size(); i++) {
			const Vector4 o = got[i];
			const Vector2i k = chunk_of(o.x, o.z);
			if (!wanted.has(k)) {
				continue; // A chunk fetched before (the span covers some).
			}
			chunks[k].push_back(o);
			max_radius = MAX(max_radius, float(o.w));
			if (r_new) {
				r_new->push_back(o);
			}
		}
		return true;
	}
	// The stones of the fetched chunks over p_rect, appended to r_out.
	void gather(const Rect2 &p_rect, PackedVector4Array &r_out) const {
		const Vector2i c0 = chunk_of(p_rect.position.x, p_rect.position.y);
		const Vector2i c1 = chunk_of(p_rect.get_end().x, p_rect.get_end().y);
		for (int z = c0.y; z <= c1.y; z++) {
			for (int x = c0.x; x <= c1.x; x++) {
				if (const PackedVector4Array *c = chunks.getptr(Vector2i(x, z))) {
					r_out.append_array(*c);
				}
			}
		}
	}
	// Every stone fetched, appended to r_out.
	void gather_all(PackedVector4Array &r_out) const {
		for (const KeyValue<Vector2i, PackedVector4Array> &kv : chunks) {
			r_out.append_array(kv.value);
		}
	}
};
