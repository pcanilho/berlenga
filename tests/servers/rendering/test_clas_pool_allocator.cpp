/**************************************************************************/
/*  test_clas_pool_allocator.cpp                                          */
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

TEST_FORCE_LINK(test_clas_pool_allocator)

#include "core/math/random_pcg.h"
#include "servers/rendering/storage/clas_pool_allocator.h"

namespace TestClasPoolAllocator {

TEST_CASE("[ClasPoolAllocator] Allocations are aligned, at least the minimum, and never overlap") {
	ClasPoolAllocator allocator;
	allocator.configure(1024 * 1024);
	const uint32_t a = allocator.allocate(100); // 32 units.
	const uint32_t b = allocator.allocate(10000); // 79 units.
	REQUIRE(a != ClasPoolAllocator::INVALID);
	REQUIRE(b != ClasPoolAllocator::INVALID);
	CHECK(a % ClasPoolAllocator::UNIT_BYTES == 0);
	CHECK(b % ClasPoolAllocator::UNIT_BYTES == 0);
	CHECK((b >= a + 32 * 128 || a >= b + 79 * 128));
	CHECK(allocator.get_used_units() == 32 + 79);
}

TEST_CASE("[ClasPoolAllocator] Freed gaps are reused best fit, and a full pool refuses") {
	ClasPoolAllocator allocator;
	allocator.configure(128 * 32 * 4); // Four minimum allocations.
	uint32_t offsets[4];
	for (uint32_t i = 0; i < 4; i++) {
		offsets[i] = allocator.allocate(1);
		REQUIRE(offsets[i] != ClasPoolAllocator::INVALID);
	}
	CHECK(allocator.allocate(1) == ClasPoolAllocator::INVALID);
	CHECK(allocator.worst_case_gaps(1) == 0);
	allocator.free(offsets[1], 1);
	allocator.free(offsets[2], 1);
	CHECK(allocator.worst_case_gaps(1) == 2);
	CHECK(allocator.allocate(128 * 64) == offsets[1]); // Two units' worth merged.
	CHECK(allocator.worst_case_gaps(1) == 0);
}

TEST_CASE("[ClasPoolAllocator] Random load and unload keeps the books exact") {
	ClasPoolAllocator allocator;
	allocator.configure(8 * 1024 * 1024);
	struct Live {
		uint32_t offset;
		uint32_t bytes;
	};
	LocalVector<Live> live;
	RandomPCG rng(7);
	uint32_t refused = 0;
	for (int step = 0; step < 4000; step++) {
		if (live.size() > 0 && (rng.rand() % 3 == 0)) {
			const uint32_t i = rng.rand() % live.size();
			allocator.free(live[i].offset, live[i].bytes);
			live.remove_at_unordered(i);
		} else {
			const uint32_t bytes = 1 + rng.rand() % (64 * 1024);
			const uint32_t want = allocator.worst_case_gaps(64 * 1024);
			const uint32_t offset = allocator.allocate(bytes);
			if (offset == ClasPoolAllocator::INVALID) {
				CHECK(want == 0); // The host's guarantee: room for a largest group means a group fits.
				refused++;
			} else {
				live.push_back({ offset, bytes });
			}
		}
		uint32_t used = 0;
		for (const Live &l : live) {
			used += ClasPoolAllocator::units_for(l.bytes);
		}
		REQUIRE(used == allocator.get_used_units());
	}
	// No two live allocations overlap.
	for (uint32_t i = 0; i < live.size(); i++) {
		for (uint32_t j = i + 1; j < live.size(); j++) {
			const uint64_t ai = live[i].offset, ae = ai + ClasPoolAllocator::units_for(live[i].bytes) * 128ull;
			const uint64_t bi = live[j].offset, be = bi + ClasPoolAllocator::units_for(live[j].bytes) * 128ull;
			CHECK((ae <= bi || be <= ai));
		}
	}
}

} // namespace TestClasPoolAllocator
