/**************************************************************************/
/*  index_list_sort.h                                                     */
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

#ifdef _MSC_VER
#include <intrin.h>
#endif

// Sorts a list of indices and drops repeats, for lists of what changed in a frame: thousands of indices into a table of
// tens of thousands. One bit an index, then the bits in order: a fraction of what comparing them costs. Short or sparse
// lists are compared.
inline void sort_unique_indices(LocalVector<uint32_t> &r_indices) {
	const uint32_t count = r_indices.size();
	uint32_t last = 0;
	bool sorted = true; // Rising, with no repeats.
	for (uint32_t i = 0; i < count; i++) {
		sorted = sorted && (i == 0 || r_indices[i] > r_indices[i - 1]);
		last = MAX(last, r_indices[i]);
	}
	if (sorted) {
		return;
	}
	const uint32_t words = last / 64 + 1;
	uint32_t written = 0;
	if (count < 64 || words > count) {
		r_indices.sort();
		for (uint32_t i = 0; i < count; i++) {
			if (written == 0 || r_indices[i] != r_indices[written - 1]) {
				r_indices[written++] = r_indices[i];
			}
		}
	} else {
		thread_local LocalVector<uint64_t> bits;
		bits.clear();
		bits.resize_initialized(words);
		for (const uint32_t index : r_indices) {
			bits[index / 64] |= uint64_t(1) << (index % 64);
		}
		for (uint32_t w = 0; w < words; w++) {
			for (uint64_t left = bits[w]; left != 0; left &= left - 1) {
#ifdef _MSC_VER
				unsigned long bit;
				_BitScanForward64(&bit, left);
#else
				const uint32_t bit = __builtin_ctzll(left);
#endif
				r_indices[written++] = w * 64 + uint32_t(bit);
			}
		}
	}
	r_indices.resize(written);
}
