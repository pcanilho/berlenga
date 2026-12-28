/**************************************************************************/
/*  test_growing_range_pool.cpp                                           */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_growing_range_pool)

#include "core/math/random_pcg.h"
#include "servers/rendering/storage/growing_range_pool.h"

namespace TestGrowingRangePool {

TEST_CASE("[GrowingRangePool] A range given back is taken again after commit(), joined with its neighbours") {
	GrowingRangePool pool;
	uint32_t end = 0;
	const uint32_t a = pool.take(100, end);
	const uint32_t b = pool.take(50, end);
	const uint32_t c = pool.take(10, end);
	CHECK(a == 0);
	CHECK(b == 100);
	CHECK(c == 150);
	CHECK(end == 160);
	pool.give(a, 100);
	CHECK(pool.take(100, end) == 160); // Not in the frame that gave it.
	pool.commit(end);
	pool.give(b, 50);
	pool.commit(end);
	CHECK(pool.get_free() == 150);
	CHECK(pool.get_free_range_count() == 1);
	CHECK(pool.take(150, end) == 0);
	CHECK(pool.get_free() == 0);
	CHECK(end == 260);
}

TEST_CASE("[GrowingRangePool] An exact fit is found, and a free end only grows by the rest") {
	GrowingRangePool pool;
	uint32_t end = 0;
	const uint32_t a = pool.take(37, end);
	pool.take(1, end);
	const uint32_t tail = pool.take(20, end);
	pool.commit(end);
	pool.give(a, 37);
	pool.commit(end);
	CHECK(pool.take(37, end) == a); // Its bin also holds shorter ranges, so the next one alone would miss it.
	CHECK(end == 58);
	pool.give(tail, 20);
	pool.commit(end);
	CHECK(pool.take(30, end) == tail);
	CHECK(end == 68);
}

TEST_CASE("[GrowingRangePool] The end never moves back, also when shorter ranges hide a free end that fits") {
	GrowingRangePool pool;
	uint32_t end = 0;
	uint32_t shorter[24];
	for (uint32_t &begin : shorter) {
		begin = pool.take(64, end);
		pool.take(1, end);
	}
	const uint32_t tail = pool.take(71, end);
	const uint32_t full = end;
	pool.commit(end);
	pool.give(tail, 71);
	pool.commit(end);
	for (const uint32_t begin : shorter) {
		pool.give(begin, 64); // The same bin as the tail, and found before it.
	}
	pool.commit(end);
	CHECK(pool.take(70, end) == tail);
	CHECK(end == full);
	CHECK(pool.get_free() == 24 * 64 + 1);
	CHECK(pool.take(1, end) == tail + 70);
	CHECK(end == full);
}

TEST_CASE("[GrowingRangePool] Ranges in use never overlap, and the array stays near what is in use") {
	GrowingRangePool pool;
	RandomPCG rng(20261228);
	uint32_t end = 0;
	struct Held {
		uint32_t begin = 0;
		uint32_t size = 0;
	};
	LocalVector<Held> held;
	LocalVector<uint8_t> used;
	uint32_t in_use = 0;
	uint32_t most_in_use = 0;
	bool overlap = false;
	bool counted = true;
	for (uint32_t frame = 0; frame < 2000; frame++) {
		for (uint32_t i = 0; i < 40; i++) {
			if (held.size() > 1500 || (held.size() > 500 && rng.rand() % 2 == 0)) {
				const uint32_t at = rng.rand() % held.size();
				const Held range = held[at];
				held.remove_at_unordered(at);
				pool.give(range.begin, range.size);
				for (uint32_t e = range.begin; e < range.begin + range.size; e++) {
					used[e] = 2; // Not to be handed out before commit().
				}
				in_use -= range.size;
			} else {
				Held range;
				range.size = 1 + (rng.rand() % 8 == 0 ? rng.rand() % 900 : rng.rand() % 60);
				range.begin = pool.take(range.size, end);
				if (used.size() < end) {
					const uint32_t old = used.size();
					used.resize(end);
					for (uint32_t e = old; e < end; e++) {
						used[e] = 0;
					}
				}
				for (uint32_t e = range.begin; e < range.begin + range.size; e++) {
					overlap = overlap || used[e] != 0;
					used[e] = 1;
				}
				held.push_back(range);
				in_use += range.size;
			}
		}
		most_in_use = MAX(most_in_use, in_use);
		counted = counted && pool.get_free() + in_use == end;
		pool.commit(end);
		counted = counted && pool.get_free() + in_use == end;
		for (uint32_t e = 0; e < used.size(); e++) {
			used[e] = used[e] == 2 ? 0 : used[e];
		}
	}
	CHECK_FALSE(overlap);
	CHECK(counted);
	CHECK(end < most_in_use + most_in_use / 2);
	for (const Held &range : held) {
		pool.give(range.begin, range.size);
	}
	pool.commit(end);
	CHECK(pool.get_free() == end);
	CHECK(pool.get_free_range_count() == 1);
}

} // namespace TestGrowingRangePool
