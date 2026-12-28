/**************************************************************************/
/*  slow_frame_ticks.h                                                    */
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

// Fewer, longer physics steps while frames are slow. A frame of 150 ms at 60 steps a second holds nine steps, whose own
// time makes the next frame slower still ("Fix Your Timestep", Fiedler 2004: the spiral of death), and draws only the last.
// So while frames stay slow the rate drops to a lower one, and comes back once they are fast again. With physics
// interpolation a frame without a step is drawn between two, so the rate may drop as soon as a frame needs more than one
// step; without it, only once every frame still has a step of the lower rate.
class SlowFrameTicks {
	static constexpr double SMOOTHING = 0.5; // s, of the mean frame time
	static constexpr double LONGEST = 0.25; // s: a freeze while something loads counts as one slow frame, not as many
	static constexpr double SLOW_FOR = 1.0; // s of slow frames before the rate drops
	static constexpr int SLOW_FRAMES = 10; // and at least as many of them
	static constexpr double FAST_FOR = 2.0; // s of fast frames before it comes back
	static constexpr double FAST_FOR_MOST = 32.0;
	static constexpr double RELAPSE = 10.0; // s: slow again this soon after it came back, it stays down for twice as long

	int base = 0; // the project's own rate while the lower one runs, else 0
	int lower = 0; // that lower one
	double mean = 0.0;
	double held = 0.0;
	int frames = 0;
	double fast_for = FAST_FOR;
	double since_back = Math::INF;

public:
	bool is_slow() const { return base > 0; }

	// The rate from this frame on. p_ticks: the rate that runs. p_slow_ticks: the lower one, 0 = never.
	int update(int p_ticks, int p_slow_ticks, double p_frame, bool p_interpolated) {
		if (base > 0 && (p_ticks != lower || p_slow_ticks != lower)) {
			p_ticks = p_ticks == lower ? base : p_ticks; // The setting changed, or the game set a rate of its own.
			base = 0;
			held = 0.0;
			frames = 0;
		}
		const int full = base > 0 ? base : p_ticks;
		if (p_slow_ticks <= 0 || full <= p_slow_ticks) {
			*this = SlowFrameTicks();
			return p_ticks;
		}
		const double frame = CLAMP(p_frame, 0.0, LONGEST);
		mean = mean > 0.0 ? Math::lerp(mean, frame, 1.0 - Math::exp(-frame / SMOOTHING)) : frame;
		since_back += frame;
		// Frames a second under which the rate drops, and over which it comes back.
		const double low = p_interpolated ? 0.7 * full : 0.9 * p_slow_ticks;
		const double high = p_interpolated ? 0.85 * full : 1.1 * p_slow_ticks;
		const bool beyond = base > 0 ? mean * high < 1.0 : mean * low > 1.0;
		held = beyond ? held + frame : 0.0;
		frames = beyond ? frames + 1 : 0;
		if (base == 0 && held >= SLOW_FOR && frames >= SLOW_FRAMES) {
			fast_for = since_back < RELAPSE ? MIN(fast_for * 2.0, FAST_FOR_MOST) : FAST_FOR;
			base = full;
			lower = p_slow_ticks;
			held = 0.0;
			frames = 0;
			return p_slow_ticks;
		}
		if (base > 0 && held >= fast_for) {
			base = 0;
			held = 0.0;
			frames = 0;
			since_back = 0.0;
			return full;
		}
		return p_ticks;
	}

	// The most steps in one frame: as much time as at the project's own rate.
	int max_steps(int p_max_steps, int p_ticks) const {
		return base > 0 ? MAX(1, int(Math::ceil(double(p_max_steps) * p_ticks / base))) : p_max_steps;
	}
};
