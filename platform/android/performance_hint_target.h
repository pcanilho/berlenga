/**************************************************************************/
/*  performance_hint_target.h                                             */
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

#include "core/math/math_funcs.h"
#include "core/typedefs.h"

// The time a frame should take, for Android's performance hints: the shortest one the phone can hold, in whole refreshes of
// the screen. Against the fastest rate alone, a project steady at 60 on a 120 Hz screen would count as late for good and
// keep the highest clocks until the phone is hot. Against the rate it holds now, a phone whose GPU fell to a low clock would never
// be asked for more. So it tries the fastest rate, settles on the one that fits the work, and tries again now and then.
class PerformanceHintTarget {
	static constexpr int64_t SECOND = 1000000000;
	static constexpr int TRY_SECONDS = 5; // Late for so long means that higher clocks did not do it.
	static constexpr int FIRST_PAUSE = 30; // Seconds until the next try, twice as long after each one in vain.
	static constexpr int LONGEST_PAUSE = 240;
	static constexpr int MOST_REFRESHES = 12;

	int64_t interval = 0; // The fastest rate's.
	int refreshes = 1;
	int64_t second_start = 0;
	int64_t sum = 0;
	int frames = 0;
	int late_seconds = 0;
	int steady_seconds = 0;
	int pause = FIRST_PAUSE;
	int64_t settled_work = 0;
	int settled_refreshes = 1;

	void _try() {
		refreshes = 1;
		late_seconds = 0;
		steady_seconds = 0;
	}

public:
	void reset(int64_t p_interval) {
		*this = PerformanceHintTarget();
		interval = p_interval;
	}

	int64_t get() const { return interval * refreshes; }

	// After each frame. p_settle: false where frames don't wait for the screen, as every bit of speed shows there.
	void frame(int64_t p_now, int64_t p_work, bool p_settle) {
		if (interval <= 0) {
			return;
		}
		if (!p_settle) {
			reset(interval);
			return;
		}
		sum += p_work;
		frames++;
		if (second_start == 0) {
			second_start = p_now;
		}
		if (p_now - second_start < SECOND) {
			return;
		}
		const int64_t work = sum / frames;
		second_start = p_now;
		sum = 0;
		frames = 0;

		if (work > get() + get() / 50) {
			steady_seconds = 0;
			if (++late_seconds < TRY_SECONDS) {
				return;
			}
			late_seconds = 0;
			// 2% over a rate still counts as holding it.
			refreshes = CLAMP(int(Math::ceil(double(work) / double(interval) - 0.02)), 1, MOST_REFRESHES);
			pause = refreshes >= settled_refreshes && settled_refreshes > 1 ? MIN(pause * 2, LONGEST_PAUSE) : FIRST_PAUSE;
			settled_refreshes = refreshes;
			settled_work = work;
			return;
		}
		late_seconds = 0;
		if (refreshes == 1) {
			settled_refreshes = 1;
			pause = FIRST_PAUSE;
			return;
		}
		if (work < settled_work * 85 / 100 || ++steady_seconds >= pause) { // (Lighter work: the scene changed.)
			_try();
		}
	}
};
