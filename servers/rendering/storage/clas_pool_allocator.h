/**************************************************************************/
/*  clas_pool_allocator.h                                                 */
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

#include "core/templates/local_vector.h"
#include "core/typedefs.h"

// The persistent CLAS pool allocator of geometry streaming (docs/ideas/geometry-streaming-pool.md, step 5), as nvpro
// vk_lod_clusters allocates cluster acceleration structures (docs/clas_allocation.md): a fixed pool in units of
// UNIT_BYTES, one bit per unit, one allocation per streamed group, at least MIN_UNITS long, never moved once placed
// (so cached BLASes stay valid). A group's CLAS are built into scratch first, where their real size shows; the
// allocation then takes a free gap of that size: the smallest gap that fits, from gaps binned by size.
//
// This is the host reference of the device allocator: the step 5 compute passes (free bits, find gaps, bin them,
// allocate) follow it, and its tests pin the rules. The host never schedules more loads than worst_case_gaps() says
// fit at the largest group size, as the sample guarantees before it builds.
class ClasPoolAllocator {
public:
	static constexpr uint32_t UNIT_BYTES = 128; // Vulkan's cluster acceleration structure alignment.
	static constexpr uint32_t MIN_UNITS = 32;
	static constexpr uint32_t INVALID = 0xFFFFFFFFu;

private:
	LocalVector<uint64_t> bits; // Set = used.
	uint32_t unit_count = 0;
	uint32_t used_units = 0;

	bool _test(uint32_t p_unit) const { return (bits[p_unit >> 6] >> (p_unit & 63)) & 1; }
	void _set(uint32_t p_first, uint32_t p_count, bool p_used);

public:
	static uint32_t units_for(uint64_t p_bytes);

	void configure(uint64_t p_pool_bytes);
	uint32_t get_unit_count() const { return unit_count; }
	uint32_t get_used_units() const { return used_units; }

	// Byte offset of the new allocation, or INVALID when no gap fits.
	uint32_t allocate(uint64_t p_bytes);
	void free(uint32_t p_offset, uint64_t p_bytes);
	// How many allocations of p_bytes fit in the current gaps (each gap separately: no compaction).
	uint32_t worst_case_gaps(uint64_t p_bytes) const;
	uint32_t largest_gap_units() const;
};
