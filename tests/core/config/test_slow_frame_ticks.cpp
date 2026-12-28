/**************************************************************************/
/*  test_slow_frame_ticks.cpp                                             */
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

TEST_FORCE_LINK(test_slow_frame_ticks)

#include "core/config/slow_frame_ticks.h"

namespace TestSlowFrameTicks {

// Runs frames of one length for some seconds; the tick rate after them.
static int run(SlowFrameTicks &r_ticks, int p_ticks, double p_frame, double p_seconds, bool p_interpolated = true, int p_slow = 30) {
	for (double t = 0.0; t < p_seconds; t += p_frame) {
		p_ticks = r_ticks.update(p_ticks, p_slow, p_frame, p_interpolated);
	}
	return p_ticks;
}

TEST_CASE("[SlowFrameTicks] The rate drops while frames are slow and comes back") {
	SlowFrameTicks t;
	CHECK(run(t, 60, 1 / 60.0, 5.0) == 60);
	CHECK(run(t, 60, 1 / 30.0, 0.9) == 60);
	CHECK(run(t, 60, 1 / 30.0, 1.0) == 30);
	CHECK(t.is_slow());
	CHECK(t.max_steps(8, 30) == 4);
	// Between the two limits nothing changes.
	CHECK(run(t, 30, 1 / 46.0, 10.0) == 30);
	CHECK(run(t, 30, 1 / 60.0, 5.0) == 60);
	CHECK(t.max_steps(8, 60) == 8);
	CHECK(run(t, 60, 1 / 46.0, 10.0) == 60);
}

TEST_CASE("[SlowFrameTicks] One freeze is not slow frames") {
	SlowFrameTicks t;
	run(t, 60, 1 / 60.0, 5.0);
	CHECK(t.update(60, 30, 20.0, true) == 60);
	CHECK(run(t, 60, 1 / 60.0, 5.0) == 60);
}

TEST_CASE("[SlowFrameTicks] Without interpolation every frame keeps a step") {
	SlowFrameTicks t;
	CHECK(run(t, 60, 1 / 32.0, 10.0, false) == 60);
	CHECK(run(t, 60, 1 / 20.0, 5.0, false) == 30);
	CHECK(run(t, 30, 1 / 40.0, 5.0, false) == 60);
}

TEST_CASE("[SlowFrameTicks] A rate that brings the frames back stays") {
	// Fast frames at the lower rate, slow ones at the full one: each relapse stays down twice as long.
	SlowFrameTicks t;
	int ticks = 60;
	int changes = 0;
	double time = 0.0;
	while (time < 120.0) {
		const double frame = ticks == 60 ? 1 / 38.0 : 1 / 55.0;
		const int next = t.update(ticks, 30, frame, true);
		changes += int(next != ticks);
		ticks = next;
		time += frame;
	}
	CHECK(changes < 14);
}

TEST_CASE("[SlowFrameTicks] Off, or a rate the game set") {
	SlowFrameTicks t;
	CHECK(run(t, 60, 0.1, 10.0, true, 0) == 60);
	CHECK(run(t, 30, 0.1, 10.0) == 30);
	CHECK(run(t, 60, 0.1, 5.0) == 30);
	CHECK(t.update(120, 30, 0.1, true) == 120);
	CHECK_FALSE(t.is_slow());
	// Switched off while it runs: the project's rate is back.
	CHECK(run(t, 60, 0.1, 5.0) == 30);
	CHECK(t.update(30, 0, 0.1, true) == 60);
}

} // namespace TestSlowFrameTicks
