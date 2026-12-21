/**************************************************************************/
/*  clas_pool_allocator.cpp                                               */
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

#include "clas_pool_allocator.h"

#include "core/error/error_macros.h"

uint32_t ClasPoolAllocator::units_for(uint64_t p_bytes) {
	return MAX(uint32_t((p_bytes + UNIT_BYTES - 1) / UNIT_BYTES), MIN_UNITS);
}

void ClasPoolAllocator::configure(uint64_t p_pool_bytes) {
	unit_count = uint32_t(MIN(p_pool_bytes / UNIT_BYTES, uint64_t(INVALID - 1)));
	bits.clear();
	bits.resize((unit_count + 63) / 64);
	for (uint64_t &word : bits) {
		word = 0;
	}
	used_units = 0;
}

void ClasPoolAllocator::_set(uint32_t p_first, uint32_t p_count, bool p_used) {
	for (uint32_t u = p_first; u < p_first + p_count; u++) {
		const uint64_t mask = uint64_t(1) << (u & 63);
		if (p_used) {
			bits[u >> 6] |= mask;
		} else {
			bits[u >> 6] &= ~mask;
		}
	}
}

uint32_t ClasPoolAllocator::allocate(uint64_t p_bytes) {
	const uint32_t need = units_for(p_bytes);
	// Best fit: the smallest free gap that holds it (the device bins gaps by size and takes the first bin that fits).
	uint32_t best_first = INVALID;
	uint32_t best_size = INVALID;
	uint32_t u = 0;
	while (u < unit_count) {
		if (_test(u)) {
			u++;
			continue;
		}
		const uint32_t first = u;
		while (u < unit_count && !_test(u)) {
			u++;
		}
		const uint32_t size = u - first;
		if (size >= need && size < best_size) {
			best_first = first;
			best_size = size;
			if (size == need) {
				break;
			}
		}
	}
	if (best_first == INVALID) {
		return INVALID;
	}
	_set(best_first, need, true);
	used_units += need;
	return best_first * UNIT_BYTES;
}

void ClasPoolAllocator::free(uint32_t p_offset, uint64_t p_bytes) {
	ERR_FAIL_COND(p_offset % UNIT_BYTES != 0);
	const uint32_t first = p_offset / UNIT_BYTES;
	const uint32_t count = units_for(p_bytes);
	ERR_FAIL_COND(first + count > unit_count);
#ifdef DEV_ENABLED
	for (uint32_t u = first; u < first + count; u++) {
		DEV_ASSERT(_test(u));
	}
#endif
	_set(first, count, false);
	used_units -= count;
}

uint32_t ClasPoolAllocator::worst_case_gaps(uint64_t p_bytes) const {
	const uint32_t need = units_for(p_bytes);
	uint32_t fits = 0;
	uint32_t u = 0;
	while (u < unit_count) {
		if (_test(u)) {
			u++;
			continue;
		}
		const uint32_t first = u;
		while (u < unit_count && !_test(u)) {
			u++;
		}
		fits += (u - first) / need;
	}
	return fits;
}

uint32_t ClasPoolAllocator::largest_gap_units() const {
	uint32_t largest = 0;
	uint32_t run = 0;
	for (uint32_t u = 0; u < unit_count; u++) {
		run = _test(u) ? 0 : run + 1;
		largest = MAX(largest, run);
	}
	return largest;
}
