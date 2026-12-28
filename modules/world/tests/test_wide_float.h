/**************************************************************************/
/*  test_wide_float.h                                                     */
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

#include "../wide_float.h"

#include "core/math/random_pcg.h"
#include "tests/test_macros.h"

namespace TestWideFloat {

TEST_CASE("[WideFloat] Each lane gives what a plain float gives") {
	RandomPCG rng(7);
	int wrong = 0;
	for (int round = 0; round < 2000; round++) {
		float a[4], b[4], r[4];
		uint32_t ia[4], ib[4];
		for (int i = 0; i < 4; i++) {
			a[i] = (rng.randf() - 0.5f) * 200.0f;
			b[i] = (rng.randf() - 0.5f) * 200.0f;
			ia[i] = rng.rand();
			ib[i] = rng.rand();
		}
		const WideFloat x = WideFloat::load(a), y = WideFloat::load(b);
		auto check = [&](const WideFloat &p_got, auto p_want) {
			p_got.store(r);
			for (int i = 0; i < 4; i++) {
				wrong += r[i] == p_want(i) ? 0 : 1;
			}
		};
		check(x + y, [&](int i) { return a[i] + b[i]; });
		check(x - y, [&](int i) { return a[i] - b[i]; });
		check(x * y, [&](int i) { return a[i] * b[i]; });
		check(x / y, [&](int i) { return a[i] / b[i]; });
		check(x.abs().sqrt(), [&](int i) { return Math::sqrt(Math::abs(a[i])); });
		check(WideFloat::min(x, y), [&](int i) { return MIN(a[i], b[i]); });
		check(WideFloat::max(x, y), [&](int i) { return MAX(a[i], b[i]); });
		check(WideFloat::select(x < y, x * 2.0f, y), [&](int i) { return a[i] < b[i] ? a[i] * 2.0f : b[i]; });
		const WideInt p = WideInt::of(ia[0], ia[1], ia[2], ia[3]), q = WideInt::of(ib[0], ib[1], ib[2], ib[3]);
		check(WideFloat::from_int(((p * q + p) ^ q.shift_right<7>() ^ q.shift_left<3>()) & WideInt::all(0xffffffu)), [&](int i) { return float(((ia[i] * ib[i] + ia[i]) ^ (ib[i] >> 7) ^ (ib[i] << 3)) & 0xffffffu); });
	}
	CHECK(wrong == 0);
}

TEST_CASE("[WideFloat] Sine and cosine") {
	float worst = 0.0f;
	for (int i = -40000; i < 40000; i++) {
		const float angle = i * 0.0123f;
		WideFloat s, c;
		WideFloat::all(angle).sincos(s, c);
		float rs[4], rc[4];
		s.store(rs);
		c.store(rc);
		worst = MAX(worst, MAX(Math::abs(rs[2] - float(std::sin(double(angle)))), Math::abs(rc[1] - float(std::cos(double(angle))))));
	}
	CHECK(worst < 2e-7f);
}

TEST_CASE("[WideFloat] What is not finite, and a zero vector") {
	const float a[4] = { 1.0f, INFINITY, -INFINITY, NAN };
	const WideFloat x = WideFloat::load(a);
	float r[4];
	WideFloat::where(x.is_finite(), WideFloat::all(1.0f)).store(r);
	CHECK(r[0] == 1.0f);
	CHECK(r[1] == 0.0f);
	CHECK(r[2] == 0.0f);
	CHECK(r[3] == 0.0f);
	const WideVector3 zero = { WideFloat::all(0.0f), WideFloat::all(0.0f), WideFloat::all(0.0f) };
	zero.normalized().y.store(r);
	CHECK(r[0] == 0.0f);
}

} // namespace TestWideFloat
