/**************************************************************************/
/*  vegetation_obstacles.cpp                                              */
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

#include "vegetation_obstacles.h"

#include "core/os/mutex.h"

// The shared stores alive, not held: a store leaves the list as its last field lets go of it (a worker's job may be
// the last to).
static Mutex rock_stores_lock;
static LocalVector<VegetationRocks *> rock_stores;

Ref<VegetationRocks> VegetationRocks::for_field(Object *p_rocks, float p_min_size) {
	ERR_FAIL_NULL_V(p_rocks, Ref<VegetationRocks>());
	const int64_t now = p_rocks->has_method(SNAME("get_obstacles_version")) ? int64_t(p_rocks->call(SNAME("get_obstacles_version"))) : -1;
	MutexLock guard(rock_stores_lock);
	if (now >= 0) {
		for (VegetationRocks *store : rock_stores) {
			if (store->version == now && store->reads(p_rocks, p_min_size)) {
				Ref<VegetationRocks> found(store);
				if (found.is_valid()) { // Null when its last field is letting go of it right now.
					return found;
				}
			}
		}
	}
	Ref<VegetationRocks> made;
	made.instantiate();
	made->source = p_rocks->get_instance_id();
	made->min_size = p_min_size;
	made->version = now;
	if (now >= 0) {
		rock_stores.push_back(made.ptr());
	}
	return made;
}

VegetationRocks::~VegetationRocks() {
	if (version >= 0) {
		MutexLock guard(rock_stores_lock);
		rock_stores.erase(this);
	}
}

Rect2 VegetationRocks::_missing_in(const Rect2 &p_rect, HashMap<Vector2i, Chunk> &r_missing) const {
	const Vector2i c0 = chunk_of_cell(cell_of(p_rect.position.x, p_rect.position.y));
	const Vector2i c1 = chunk_of_cell(cell_of(p_rect.get_end().x, p_rect.get_end().y));
	Vector2i lo(INT32_MAX, INT32_MAX), hi(INT32_MIN, INT32_MIN);
	for (int z = c0.y; z <= c1.y; z++) {
		for (int x = c0.x; x <= c1.x; x++) {
			const Vector2i k(x, z);
			if (!chunks.has(k)) {
				r_missing.insert(k, Chunk());
				lo = lo.min(k);
				hi = hi.max(k);
			}
		}
	}
	return r_missing.is_empty() ? Rect2() : Rect2(Vector2(lo) * CHUNK, Vector2(hi - lo + Vector2i(1, 1)) * CHUNK);
}

bool VegetationRocks::ready(Object *p_rocks, const Rect2 &p_rect) const {
	if (!p_rocks || !p_rect.has_area() || !p_rocks->has_method(SNAME("request_obstacles"))) {
		return true;
	}
	HashMap<Vector2i, Chunk> missing;
	const Rect2 span = _missing_in(p_rect, missing);
	return missing.is_empty() || bool(p_rocks->call(SNAME("request_obstacles"), span));
}

void VegetationRocks::fetch(Object *p_rocks, const Rect2 &p_rect) {
	if (!p_rocks || !p_rect.has_area()) {
		return;
	}
	HashMap<Vector2i, Chunk> fresh;
	const Rect2 span = _missing_in(p_rect, fresh);
	if (fresh.is_empty()) {
		return;
	}
	const PackedVector4Array got = p_rocks->call(SNAME("get_obstacles"), span, min_size);
	// Two passes, counting then filling, so each chunk's arrays are made once at their size.
	constexpr int CELLS = CHUNK_CELLS * CHUNK_CELLS;
	float widest = max_radius;
	uint32_t added = 0;
	for (int pass = 0; pass < 2; pass++) {
		for (const Vector4 &o : got) {
			if (o.w <= 0.0f) {
				continue;
			}
			const Vector2i cell = cell_of(o.x, o.z);
			Chunk *chunk = fresh.getptr(chunk_of_cell(cell));
			if (!chunk) {
				continue; // A chunk fetched before (the span covers some).
			}
			const int i = index_in_chunk(cell);
			if (pass == 0) {
				if (chunk->start.is_empty()) {
					chunk->start.resize_initialized(CELLS + 1);
				}
				chunk->start[i + 1]++; // Counts, shifted by one for the running sum.
				widest = MAX(widest, float(o.w));
				added++;
			} else {
				chunk->stones[chunk->start[i]++] = o; // start runs as each cell's write cursor.
			}
		}
		for (KeyValue<Vector2i, Chunk> &kv : fresh) {
			LocalVector<uint32_t> &start = kv.value.start;
			if (start.is_empty()) {
				continue;
			}
			if (pass == 0) {
				for (int c = 0; c < CELLS; c++) {
					start[c + 1] += start[c];
				}
				kv.value.stones.resize(start[CELLS]);
			} else {
				// The cursors ended at each cell's end, the next cell's start: back by one.
				for (int c = CELLS; c > 0; c--) {
					start[c] = start[c - 1];
				}
				start[0] = 0;
			}
		}
	}
	RWLockWrite guard(lock);
	for (KeyValue<Vector2i, Chunk> &kv : fresh) {
		chunks.insert(kv.key, std::move(kv.value));
	}
	max_radius = widest;
	stone_count += added;
}

void VegetationRocks::gather(const Rect2 &p_rect, PackedVector4Array &r_out) const {
	const Vector2i c0 = chunk_of_cell(cell_of(p_rect.position.x, p_rect.position.y));
	const Vector2i c1 = chunk_of_cell(cell_of(p_rect.get_end().x, p_rect.get_end().y));
	for (int z = c0.y; z <= c1.y; z++) {
		for (int x = c0.x; x <= c1.x; x++) {
			const Chunk *chunk = chunks.getptr(Vector2i(x, z));
			if (!chunk || chunk->stones.is_empty()) {
				continue;
			}
			const int64_t at = r_out.size();
			r_out.resize(at + chunk->stones.size());
			memcpy(r_out.ptrw() + at, chunk->stones.ptr(), sizeof(Vector4) * chunk->stones.size());
		}
	}
}
