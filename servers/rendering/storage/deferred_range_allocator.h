/**************************************************************************/
/*  deferred_range_allocator.h                                            */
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

#include <cstdint>

// First-fit ranges of one fixed buffer whose freed ranges come back only once every frame that could still read them
// has finished (frames in flight: the frame ring). Free ranges stay sorted by offset and coalesced. Used for the level
// BLAS pool (docs/ideas/geometry-streaming-pool.md "Level BLAS pool").
class DeferredRangeAllocator {
public:
	struct Range {
		uint64_t offset = 0;
		uint64_t size = 0;
		uint64_t frame = 0;
	};

	void reset(uint64_t p_offset, uint64_t p_size) {
		free_ranges.clear();
		deferred.clear();
		used = 0;
		if (p_size > 0) {
			Range r;
			r.offset = p_offset;
			r.size = p_size;
			free_ranges.push_back(r);
		}
	}

	bool alloc(uint64_t p_size, uint64_t &r_offset) {
		for (uint32_t i = 0; i < free_ranges.size(); i++) {
			if (free_ranges[i].size < p_size) {
				continue;
			}
			r_offset = free_ranges[i].offset;
			free_ranges[i].offset += p_size;
			free_ranges[i].size -= p_size;
			if (free_ranges[i].size == 0) {
				free_ranges.remove_at(i);
			}
			used += p_size;
			return true;
		}
		return false;
	}

	// The range was last read in p_frame.
	void free(uint64_t p_offset, uint64_t p_size, uint64_t p_frame) {
		Range r;
		r.offset = p_offset;
		r.size = p_size;
		r.frame = p_frame;
		deferred.push_back(r);
	}

	// Ranges freed at least p_delay frames before p_frame go back.
	void release(uint64_t p_frame, uint64_t p_delay) {
		uint32_t kept = 0;
		for (uint32_t i = 0; i < deferred.size(); i++) {
			const Range r = deferred[i];
			if (p_frame < r.frame + p_delay) {
				deferred[kept++] = r;
				continue;
			}
			uint32_t at = 0;
			while (at < free_ranges.size() && free_ranges[at].offset < r.offset) {
				at++;
			}
			free_ranges.insert(at, r);
			if (at + 1 < free_ranges.size() && free_ranges[at].offset + free_ranges[at].size == free_ranges[at + 1].offset) {
				free_ranges[at].size += free_ranges[at + 1].size;
				free_ranges.remove_at(at + 1);
			}
			if (at > 0 && free_ranges[at - 1].offset + free_ranges[at - 1].size == free_ranges[at].offset) {
				free_ranges[at - 1].size += free_ranges[at].size;
				free_ranges.remove_at(at);
			}
			used -= r.size;
		}
		deferred.resize(kept);
	}

	uint64_t get_used() const { return used; } // Allocated plus waiting for their frames.
	uint64_t get_largest_free() const {
		uint64_t largest = 0;
		for (const Range &r : free_ranges) {
			largest = r.size > largest ? r.size : largest;
		}
		return largest;
	}
	uint64_t get_waiting() const {
		uint64_t waiting = 0;
		for (const Range &r : deferred) {
			waiting += r.size;
		}
		return waiting;
	}
	uint32_t get_free_range_count() const { return free_ranges.size(); }
	// The largest contiguous run once every waiting range is back: what evicting more could still be waiting for.
	uint64_t get_largest_run_with_waiting() const {
		LocalVector<Range> all;
		for (const Range &r : free_ranges) {
			all.push_back(r);
		}
		for (const Range &r : deferred) {
			all.push_back(r);
		}
		// Insertion sort by offset (few ranges); free and waiting ranges never overlap.
		for (uint32_t i = 1; i < all.size(); i++) {
			const Range r = all[i];
			uint32_t j = i;
			while (j > 0 && all[j - 1].offset > r.offset) {
				all[j] = all[j - 1];
				j--;
			}
			all[j] = r;
		}
		uint64_t largest = 0;
		uint64_t run = 0;
		uint64_t end = 0;
		for (uint32_t i = 0; i < all.size(); i++) {
			run = (i > 0 && all[i].offset == end) ? run + all[i].size : all[i].size;
			end = all[i].offset + all[i].size;
			largest = run > largest ? run : largest;
		}
		return largest;
	}

private:
	LocalVector<Range> free_ranges; // Sorted by offset, coalesced.
	LocalVector<Range> deferred;
	uint64_t used = 0;
};
