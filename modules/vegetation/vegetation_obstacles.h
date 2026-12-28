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
#include "core/object/ref_counted.h"
#include "core/os/rw_lock.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/variant/variant.h"

// The rocks of a RockField3D (its get_obstacles()), fetched as the plant fields need them, in square chunks, instead of
// one world-wide array: a field asks for the rocks round the tiles it is about to place, on the main thread
// (RockField3D places its stone cells there), and the chunks are kept. A stone belongs to the chunk its centre is in
// (get_obstacles() keeps the stones whose centre is in its rect), so the chunks hold exactly the stones of a
// world-wide query, each once.
//
// Every plant field that reads the same rock field with the same smallest size shares one store (for_field()), and a
// chunk is its own index: its stones lie sorted by grid cell behind one table of offsets, so a stone costs the 16
// bytes it is made of, whatever the number of fields.
class VegetationRocks : public RefCounted {
	GDSOFTCLASS(VegetationRocks, RefCounted);

public:
	static constexpr float CELL = 4.0f; // VegetationObstacles' cells.
	static constexpr int CHUNK_CELLS = 8;
	static constexpr float CHUNK = CELL * CHUNK_CELLS;
	struct Chunk {
		LocalVector<Vector4> stones; // By cell, and in each cell in get_obstacles()' order.
		LocalVector<uint32_t> start; // CHUNK_CELLS * CHUNK_CELLS + 1 offsets into stones (empty without stones).
	};

private:
	ObjectID source;
	float min_size = 0.0f;
	int64_t version = -1; // The rock field's get_obstacles_version() when the store was made; -1 without one: not shared.
	HashMap<Vector2i, Chunk> chunks;
	float max_radius = 0.0f; // The widest stone fetched so far.
	uint32_t stone_count = 0;
	// The chunks over p_rect not fetched yet, and the rect they span.
	Rect2 _missing_in(const Rect2 &p_rect, HashMap<Vector2i, Chunk> &r_missing) const;

public:
	// Fetching is the main thread's; a worker reading while another field may fetch holds this for reading.
	RWLock lock;

	// The store of a rock field: the one another plant field already reads, unless the rocks were placed again since
	// it was made. Main thread.
	static Ref<VegetationRocks> for_field(Object *p_rocks, float p_min_size);
	~VegetationRocks();

	// Whether fetch() over p_rect answers without placing stones; if not, the rock field places them on its workers
	// (RockField3D.request_obstacles()) and a later frame asks again. Main thread.
	bool ready(Object *p_rocks, const Rect2 &p_rect) const;
	bool reads(const Object *p_rocks, float p_min_size) const { return p_rocks && p_rocks->get_instance_id() == source && min_size == p_min_size; }
	// Fetches the chunks over p_rect not fetched yet, with one get_obstacles() call over the rect they span (the
	// rock field places their cells on its workers together). Main thread.
	void fetch(Object *p_rocks, const Rect2 &p_rect);
	// The stones of the fetched chunks over p_rect, appended to r_out.
	void gather(const Rect2 &p_rect, PackedVector4Array &r_out) const;
	bool is_empty() const { return stone_count == 0; }
	float get_max_radius() const { return max_radius; }
	int get_chunk_count() const { return chunks.size(); }

	static Vector2i cell_of(real_t p_x, real_t p_z) { return Vector2i(int(Math::floor(p_x / CELL)), int(Math::floor(p_z / CELL))); }
	static Vector2i chunk_of_cell(const Vector2i &p_cell) { return Vector2i(p_cell.x >> 3, p_cell.y >> 3); }
	static int index_in_chunk(const Vector2i &p_cell) { return (p_cell.y & (CHUNK_CELLS - 1)) * CHUNK_CELLS + (p_cell.x & (CHUNK_CELLS - 1)); }
	// Looks cells up, keeping the chunk of the last one: neighbours mostly lie in the same chunk.
	struct Reader {
		const VegetationRocks *rocks = nullptr;
		const Chunk *chunk = nullptr;
		Vector2i at = Vector2i(INT32_MAX, INT32_MAX);
		const Vector4 *cell(const Vector2i &p_cell, uint32_t &r_count) {
			r_count = 0;
			if (!rocks) {
				return nullptr;
			}
			const Vector2i k = chunk_of_cell(p_cell);
			if (k != at) {
				at = k;
				chunk = rocks->chunks.getptr(k);
			}
			if (!chunk || chunk->stones.is_empty()) {
				return nullptr;
			}
			const int i = index_in_chunk(p_cell);
			r_count = chunk->start[i + 1] - chunk->start[i];
			return chunk->stones.ptr() + chunk->start[i];
		}
	};
};
static_assert(VegetationRocks::CHUNK_CELLS == 8, "chunk_of_cell() shifts by 3.");

// Rocks and other solid things standing on the ground that plants cannot grow through: boulders
// (TerrainGenerator3D.get_boulders()), stones, posts. Each is a disc on the ground, (x, ground y,
// z, radius), radius where the rock meets the soil. A grid of 4 m cells finds the ones near a point:
// its own items, and the stones of a rock field's shared store when it has one.
struct VegetationObstacles {
	static constexpr float CELL = VegetationRocks::CELL;
	LocalVector<Vector4> items;
	HashMap<Vector2i, LocalVector<uint32_t>> grid;
	float max_radius = 0.0f; // Of the items; reach_radius() counts the store too.
	Ref<VegetationRocks> rocks;

	// The items anew; the store stays.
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

	bool is_empty() const { return items.is_empty() && (rocks.is_null() || rocks->is_empty()); }
	float reach_radius() const { return rocks.is_valid() ? MAX(max_radius, rocks->get_max_radius()) : max_radius; }

	// Calls p_visit(disc, index) for every disc whose centre is in the cells p_from to p_to: the items with their
	// index, the store's stones with -1.
	template <typename F>
	void visit(const Vector2i &p_from, const Vector2i &p_to, F p_visit) const {
		VegetationRocks::Reader reader;
		reader.rocks = rocks.ptr();
		for (int z = p_from.y; z <= p_to.y; z++) {
			for (int x = p_from.x; x <= p_to.x; x++) {
				const Vector2i c(x, z);
				if (const LocalVector<uint32_t> *bucket = grid.getptr(c)) {
					for (uint32_t i : *bucket) {
						p_visit(items[i], int(i));
					}
				}
				uint32_t count = 0;
				const Vector4 *stones = reader.cell(c, count);
				for (uint32_t i = 0; i < count; i++) {
					p_visit(stones[i], -1);
				}
			}
		}
	}

	// The distance from a point on the ground to the nearest obstacle's edge (negative inside it),
	// looked for out to p_reach past the edges; p_reach + 1 when none is that near (an edge further
	// than p_reach never counts, so a grid of only the obstacles near the point answers the same). r_away, if
	// given, gets the unit direction from that obstacle's centre to the point.
	float clearance(const Vector2 &p_xz, float p_reach, Vector2 *r_away = nullptr, int *r_index = nullptr) const {
		float best = p_reach + 1.0f;
		if (is_empty()) {
			return best;
		}
		const int r = int(Math::ceil((reach_radius() + p_reach) / CELL));
		const Vector2i c(int(Math::floor(p_xz.x / CELL)), int(Math::floor(p_xz.y / CELL)));
		visit(c - Vector2i(r, r), c + Vector2i(r, r), [&](const Vector4 &o, int i) {
			const Vector2 to(p_xz.x - float(o.x), p_xz.y - float(o.z));
			const float d = to.length() - float(o.w);
			if (d < best && d <= p_reach) {
				best = d;
				if (r_index) {
					*r_index = i;
				}
				if (r_away) {
					*r_away = to.length_squared() > 1e-12f ? to.normalized() : Vector2(1.0f, 0.0f);
				}
			}
		});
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
		if (is_empty()) {
			return second;
		}
		const int r = int(Math::ceil((reach_radius() + p_reach) / CELL));
		const Vector2i c(int(Math::floor(p_xz.x / CELL)), int(Math::floor(p_xz.y / CELL)));
		visit(c - Vector2i(r, r), c + Vector2i(r, r), [&](const Vector4 &o, int) {
			const float d = Vector2(p_xz.x - float(o.x), p_xz.y - float(o.z)).length() - float(o.w);
			if (d > p_reach) {
				return; // Only within the reach: the answer is the same whichever grid holds the rocks.
			}
			if (d < first) {
				second = first;
				first = d;
			} else if (d < second) {
				second = d;
			}
		});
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
		if (is_empty()) {
			return best;
		}
		const int r = int(Math::ceil((reach_radius() + p_reach) / CELL));
		const Vector2i c(int(Math::floor(p_xz.x / CELL)), int(Math::floor(p_xz.y / CELL)));
		visit(c - Vector2i(r, r), c + Vector2i(r, r), [&](const Vector4 &o, int) {
			const float rise = float(o.y) - p_y;
			if (rise <= 0.05f) {
				return;
			}
			const Vector2 to(float(o.x) - p_xz.x, float(o.z) - p_xz.y);
			const float len = to.length();
			const float d = len - float(o.w);
			if (d > p_reach) {
				return;
			}
			const float side = len > 1e-4f ? 0.75f + 0.25f * to.y / len : 1.0f;
			best = MAX(best, CLAMP(side * rise / MAX(d, 0.05f), 0.0f, 1.0f));
		});
		return best;
	}

	// Whether a point lies within p_margin of an obstacle.
	bool blocks(const Vector2 &p_xz, float p_margin) const {
		return !is_empty() && clearance(p_xz, p_margin) < p_margin;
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
	LocalVector<uint32_t> start; // nx * nz + 1 offsets into discs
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
		const float reach = p_source.reach_radius() + p_margin;
		const Vector2i b0(int(Math::floor((p_rect.position.x - reach) / VegetationObstacles::CELL)), int(Math::floor((p_rect.position.y - reach) / VegetationObstacles::CELL)));
		const Vector2i b1(int(Math::floor((p_rect.position.x + p_rect.size.x + reach) / VegetationObstacles::CELL)), int(Math::floor((p_rect.position.y + p_rect.size.y + reach) / VegetationObstacles::CELL)));
		for (int pass = 0; pass < 2; pass++) {
			// Every disc whose centre's bucket can reach the rect, as VegetationObstacles::clearance() looks them up.
			p_source.visit(b0, b1, [&](const Vector4 &o, int) {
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
			});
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
