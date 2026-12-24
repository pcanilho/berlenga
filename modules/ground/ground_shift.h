/**************************************************************************/
/*  ground_shift.h                                                        */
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

#include "core/math/vector2i.h"
#include "core/typedefs.h"

#include <cstring>
#include <type_traits>

// The window of p_n x p_n points over r_values moves by p_move of them: what it still covers keeps its value, moved in
// place, and what comes in is p_new. p_stride values a point.
template <typename T>
void ground_shift_window(T *r_values, int p_n, Vector2i p_move, int p_stride = 1, const T &p_new = T()) {
	static_assert(std::is_trivially_copyable_v<T>);
	const int x0 = CLAMP(-p_move.x, 0, p_n);
	const int x1 = CLAMP(p_n - p_move.x, 0, p_n);
	const int row = p_n * p_stride;
	for (int k = 0; k < p_n; k++) {
		// From the side it moves to, so no row is written before it is read.
		const int z = p_move.y >= 0 ? k : p_n - 1 - k;
		T *to = r_values + z * row;
		const int from = z + p_move.y;
		int a = 0;
		int b = 0;
		if (from >= 0 && from < p_n && x1 > x0) {
			a = x0 * p_stride;
			b = x1 * p_stride;
			memmove(static_cast<void *>(to + a), r_values + from * row + a + p_move.x * p_stride, (b - a) * sizeof(T));
		}
		for (int i = 0; i < a; i++) {
			to[i] = p_new;
		}
		for (int i = b; i < row; i++) {
			to[i] = p_new;
		}
	}
}
