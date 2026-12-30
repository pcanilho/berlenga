/**************************************************************************/
/*  test_performance_hint_target.cpp                                      */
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

TEST_FORCE_LINK(test_performance_hint_target)

#include "platform/android/performance_hint_target.h"

namespace TestPerformanceHintTarget {

static constexpr int64_t MS = 1000000;
static constexpr int64_t AT_120 = 8333333;

// Frames of p_work each for p_seconds, at the rate a screen would show them.
static void _run(PerformanceHintTarget &r_target, int64_t &r_now, double p_seconds, int64_t p_work, bool p_settle = true) {
	const int64_t end = r_now + int64_t(p_seconds * 1000.0) * MS;
	while (r_now < end) {
		r_now += (p_work / AT_120 + 1) * AT_120;
		r_target.frame(r_now, p_work, p_settle);
	}
}

TEST_CASE("[PerformanceHintTarget] Holds the fastest rate while the work fits") {
	PerformanceHintTarget target;
	int64_t now = MS;
	target.reset(AT_120);
	CHECK(target.get() == AT_120);
	_run(target, now, 60.0, 7 * MS);
	CHECK(target.get() == AT_120);
}

TEST_CASE("[PerformanceHintTarget] Settles on the rate the work fits, and tries again less and less often") {
	PerformanceHintTarget target;
	int64_t now = MS;
	target.reset(AT_120);
	_run(target, now, 3.0, 14 * MS);
	CHECK_MESSAGE(target.get() == AT_120, "The clocks get a few seconds to rise.");
	_run(target, now, 5.0, 14 * MS);
	CHECK(target.get() == 2 * AT_120);

	int trying = 0;
	for (int i = 0; i < 600; i++) {
		_run(target, now, 1.0, 14 * MS);
		trying += target.get() == AT_120;
	}
	CHECK(trying >= 10);
	CHECK_MESSAGE(trying <= 40, "Seconds out of ten minutes at the highest clocks.");
}

TEST_CASE("[PerformanceHintTarget] A low clock is asked for more, and what that gives decides") {
	PerformanceHintTarget target;
	int64_t now = MS;
	target.reset(2 * AT_120); // 60 Hz.
	_run(target, now, 3.0, 25 * MS);
	CHECK(target.get() == 2 * AT_120);
	_run(target, now, 30.0, 15600000); // The clock rose.
	CHECK(target.get() == 2 * AT_120);
	_run(target, now, 10.0, 42 * MS);
	CHECK(target.get() == 6 * AT_120);
	_run(target, now, 3.0, 15 * MS);
	CHECK_MESSAGE(target.get() == 2 * AT_120, "Lighter work: the fastest rate at once.");
}

TEST_CASE("[PerformanceHintTarget] Never settles where frames don't wait for the screen") {
	PerformanceHintTarget target;
	int64_t now = MS;
	target.reset(AT_120);
	_run(target, now, 20.0, 14 * MS, false);
	CHECK(target.get() == AT_120);
}

} // namespace TestPerformanceHintTarget
