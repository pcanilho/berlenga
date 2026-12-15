/**************************************************************************/
/*  test_deferred_range_allocator.cpp                                     */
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

TEST_FORCE_LINK(test_deferred_range_allocator)

#include "core/math/random_pcg.h"
#include "servers/rendering/storage/deferred_range_allocator.h"

namespace TestDeferredRangeAllocator {

TEST_CASE("[DeferredRangeAllocator] Freed ranges come back only after the frame ring, coalesced") {
	DeferredRangeAllocator a;
	a.reset(256, 4096);
	uint64_t x = 0, y = 0, z = 0, w = 0;
	REQUIRE(a.alloc(1024, x));
	REQUIRE(a.alloc(1024, y));
	REQUIRE(a.alloc(2048, z));
	CHECK(x == 256);
	CHECK(y == 1280);
	CHECK(z == 2304);
	CHECK_FALSE(a.alloc(256, w)); // Full.
	a.free(x, 1024, 10);
	a.free(y, 1024, 10);
	a.release(11, 3); // Frames 10..12 may still read them.
	CHECK_FALSE(a.alloc(256, w));
	CHECK(a.get_waiting() == 2048);
	a.release(13, 3);
	CHECK(a.get_waiting() == 0);
	CHECK(a.get_free_range_count() == 1); // Neighbours merged.
	CHECK(a.get_largest_free() == 2048);
	REQUIRE(a.alloc(2048, w));
	CHECK(w == 256);
	CHECK(a.get_used() == 4096);
}

TEST_CASE("[DeferredRangeAllocator] Waiting ranges count only where they join a contiguous run") {
	DeferredRangeAllocator a;
	a.reset(0, 4096);
	uint64_t r[4];
	for (int i = 0; i < 4; i++) {
		REQUIRE(a.alloc(1024, r[i]));
	}
	// Free 0 and 2: 2048 waiting, but never 2048 in one piece.
	a.free(r[0], 1024, 5);
	a.free(r[2], 1024, 5);
	CHECK(a.get_largest_free() + a.get_waiting() == 2048); // The sum the old test used: would wait forever.
	CHECK(a.get_largest_run_with_waiting() == 1024);
	a.free(r[1], 1024, 6);
	CHECK(a.get_largest_run_with_waiting() == 3072);
	a.release(10, 3);
	uint64_t o = 0;
	CHECK(a.alloc(3072, o));
	CHECK(o == 0);
}

TEST_CASE("[DeferredRangeAllocator] Random use never overlaps and gives everything back") {
	DeferredRangeAllocator a;
	const uint64_t base = 512;
	const uint64_t size = 1 << 20;
	a.reset(base, size);
	struct Live {
		uint64_t offset;
		uint64_t size;
	};
	LocalVector<Live> live;
	RandomPCG rng(7);
	for (uint64_t frame = 0; frame < 2000; frame++) {
		a.release(frame, 3);
		for (int i = 0; i < 4; i++) {
			const uint64_t s = 256 * (1 + rng.rand() % 64);
			uint64_t o = 0;
			if (a.alloc(s, o)) {
				CHECK(o >= base);
				CHECK(o + s <= base + size);
				CHECK(o % 256 == base % 256);
				for (const Live &l : live) {
					CHECK((o + s <= l.offset || l.offset + l.size <= o));
				}
				live.push_back({ o, s });
			}
		}
		for (int i = 0; i < 3 && !live.is_empty(); i++) {
			const uint32_t k = rng.rand() % live.size();
			a.free(live[k].offset, live[k].size, frame);
			live.remove_at_unordered(k);
		}
	}
	for (const Live &l : live) {
		a.free(l.offset, l.size, 2000);
	}
	a.release(3000, 3);
	CHECK(a.get_used() == 0);
	CHECK(a.get_free_range_count() == 1);
	CHECK(a.get_largest_free() == size);
}

} // namespace TestDeferredRangeAllocator
