/**************************************************************************/
/*  growing_range_pool.h                                                  */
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

// Ranges of an array that grows at its end, given back and used again: segregated fits with bitmaps over the size bins
// (Masmano et al., "TLSF", 2004; Aaltonen's OffsetAllocator, 2023, which bevy_render's mesh allocator uses too), and
// boundary tags (Knuth) to join a freed range with its free neighbours. Taking and giving back a range cost the same
// however many there are. A range given back is used again only after commit(), so nothing written earlier in the frame
// can name an entry twice. docs/ideas/walking-slots.md.
class GrowingRangePool {
	static constexpr uint32_t NONE = UINT32_MAX;
	static constexpr uint32_t BINS = 32 * 8; // By the leading bit and the three after it.
	static constexpr uint32_t EXACT_TRIES = 16; // Free ranges looked at in the bin that may hold a fitting one.

	struct Block {
		uint32_t begin = 0;
		uint32_t size = 0;
		uint32_t prev = NONE; // In its bin.
		uint32_t next = NONE;
	};
	struct Given {
		uint32_t begin = 0;
		uint32_t size = 0;
	};

	LocalVector<Block> blocks;
	LocalVector<uint32_t> unused_blocks;
	LocalVector<uint32_t> tags; // At a free range's first and last entry: its block + 1. 0 elsewhere.
	LocalVector<Given> given; // Until commit().
	uint32_t bins[BINS];
	uint32_t bin_words[BINS / 32] = {};
	uint32_t free_entries = 0;
	uint32_t given_entries = 0;

	static uint32_t _bin(uint32_t p_size) {
		if (p_size < 8) {
			return p_size;
		}
		uint32_t top = 31;
		while (!(p_size >> top)) {
			top--;
		}
		return (top - 2) * 8 + ((p_size >> (top - 3)) & 7);
	}

	void _insert(uint32_t p_begin, uint32_t p_size) {
		uint32_t index = blocks.size();
		if (unused_blocks.is_empty()) {
			blocks.push_back(Block());
		} else {
			index = unused_blocks[unused_blocks.size() - 1];
			unused_blocks.resize(unused_blocks.size() - 1);
		}
		const uint32_t bin = _bin(p_size);
		Block &block = blocks[index];
		block.begin = p_begin;
		block.size = p_size;
		block.prev = NONE;
		block.next = bins[bin];
		if (block.next != NONE) {
			blocks[block.next].prev = index;
		}
		bins[bin] = index;
		bin_words[bin / 32] |= 1u << (bin % 32);
		tags[p_begin] = index + 1;
		tags[p_begin + p_size - 1] = index + 1;
		free_entries += p_size;
	}

	Block _remove(uint32_t p_index) {
		const Block block = blocks[p_index];
		const uint32_t bin = _bin(block.size);
		if (block.prev != NONE) {
			blocks[block.prev].next = block.next;
		} else {
			bins[bin] = block.next;
			if (block.next == NONE) {
				bin_words[bin / 32] &= ~(1u << (bin % 32));
			}
		}
		if (block.next != NONE) {
			blocks[block.next].prev = block.prev;
		}
		tags[block.begin] = 0;
		tags[block.begin + block.size - 1] = 0;
		free_entries -= block.size;
		unused_blocks.push_back(p_index);
		return block;
	}

	uint32_t _find(uint32_t p_count) const {
		const uint32_t bin = _bin(p_count);
		// Its own bin may hold ranges too short for it, and the next ones hold none: the first few are looked at, as the
		// same sizes come and go.
		uint32_t tries = 0;
		for (uint32_t b = bins[bin]; b != NONE && tries < EXACT_TRIES; b = blocks[b].next, tries++) {
			if (blocks[b].size >= p_count) {
				return b;
			}
		}
		for (uint32_t w = (bin + 1) / 32; w < BINS / 32; w++) {
			uint32_t word = bin_words[w];
			if (w == (bin + 1) / 32) {
				word &= ~0u << ((bin + 1) % 32);
			}
			if (word) {
				uint32_t bit = 0;
				while (!(word & (1u << bit))) {
					bit++;
				}
				return bins[w * 32 + bit];
			}
		}
		return NONE;
	}

public:
	GrowingRangePool() { clear(); }

	void clear() {
		blocks.clear();
		unused_blocks.clear();
		tags.clear();
		given.clear();
		for (uint32_t &bin : bins) {
			bin = NONE;
		}
		for (uint32_t &word : bin_words) {
			word = 0;
		}
		free_entries = 0;
		given_entries = 0;
	}

	// The first of p_count entries; r_end, the array's end, moves when no free range holds them.
	uint32_t take(uint32_t p_count, uint32_t &r_end) {
		if (p_count == 0) {
			return r_end;
		}
		const uint32_t found = _find(p_count);
		if (found != NONE) {
			const Block block = _remove(found);
			if (block.size > p_count) {
				_insert(block.begin + p_count, block.size - p_count);
			}
			return block.begin;
		}
		uint32_t begin = r_end;
		if (r_end > 0 && r_end <= tags.size() && tags[r_end - 1] != 0) {
			const Block tail = _remove(tags[r_end - 1] - 1); // A free range at the end only wants the rest.
			begin = tail.begin;
			if (tail.size > p_count) { // Large enough, but _find() stopped at shorter ones: the end stays.
				_insert(begin + p_count, tail.size - p_count);
				return begin;
			}
		}
		r_end = begin + p_count;
		return begin;
	}

	void give(uint32_t p_begin, uint32_t p_count) {
		if (p_count > 0) {
			given.push_back(Given{ p_begin, p_count });
			given_entries += p_count;
		}
	}

	// Once a frame: the ranges given back since can be taken from now on.
	void commit(uint32_t p_end) {
		const uint32_t tagged = tags.size();
		if (tagged < p_end) {
			tags.resize(p_end);
			for (uint32_t i = tagged; i < p_end; i++) {
				tags[i] = 0;
			}
		}
		for (Given range : given) {
			ERR_CONTINUE(uint64_t(range.begin) + range.size > tags.size());
			if (range.begin > 0 && tags[range.begin - 1] != 0) {
				const Block before = _remove(tags[range.begin - 1] - 1);
				range.begin = before.begin;
				range.size += before.size;
			}
			const uint32_t after = range.begin + range.size;
			if (after < tags.size() && tags[after] != 0) {
				range.size += _remove(tags[after] - 1).size;
			}
			_insert(range.begin, range.size);
		}
		given.clear();
		given_entries = 0;
	}

	uint32_t get_free() const { return free_entries + given_entries; }
	uint32_t get_free_range_count() const { return blocks.size() - unused_blocks.size(); }
};
