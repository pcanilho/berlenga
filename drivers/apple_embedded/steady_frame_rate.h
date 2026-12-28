/**************************************************************************/
/*  steady_frame_rate.h                                                   */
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

#include "core/os/mutex.h"
#include "core/templates/local_vector.h"

// Keeps a project that can't hold the screen's fastest rate on the fastest one it can hold evenly: 60 frames of equal length
// look smoother than 90 that alternate between one refresh and two. What Android's Swappy calls the automatic swap interval,
// for iPhone and iPad, which have no such library: 2 s of frames are judged at a time, more than a tenth of them late means a
// slower rate, none late and the work fitting a faster one means that one. On top of Swappy's rules, a rate that failed soon
// after it was tried is tried again later and later, until the work gets clearly lighter: another scene, judged afresh.
//
// The display link's view calls frame_begin() and frame_end(); the Metal driver tells what it waited for, how long the GPU
// was busy and when a frame reached the screen, from any thread.
class SteadyFrameRate {
	static constexpr double WINDOW = 2.0;
	static constexpr double SETTLE = 0.25; // After a change of rate, frames of both rates are in flight.
	static constexpr double WORK_MARGIN = 0.001;
	static constexpr double LATE_MARGIN = 0.002; // The screen's steps are 1/240 s and longer.
	static constexpr double PAUSE = 0.5; // Longer than any frame: the app was in the background, or loading.
	static constexpr double RETRY_MIN = 2.0;
	static constexpr double RETRY_MAX = 60.0;
	static constexpr double RETRY_SOON = 10.0;
	static constexpr double LIGHTER = 0.7;
	static constexpr uint32_t MIN_FRAMES = 20;

	mutable BinaryMutex mutex;
	LocalVector<float> rates; // Fastest first.
	uint32_t current = 0;

	double window_start = -1.0;
	double begun = 0.0;
	double waited = 0.0;
	double cpu_busy = 0.0;
	double gpu_busy = 0.0;
	double gpu_end = 0.0;
	double last_presented = 0.0;
	uint32_t frames = 0;
	uint32_t presented = 0;
	uint32_t late = 0;

	double slowed_at = -RETRY_MAX;
	double raised_at = -RETRY_MAX;
	double retry_delay = RETRY_MIN;
	double held_work = 0.0; // The most a window took at a slower rate that held, in this scene.

	void _start_window(double p_at) {
		window_start = p_at;
		cpu_busy = 0.0;
		gpu_busy = 0.0;
		frames = 0;
		presented = 0;
		late = 0;
	}

public:
	static SteadyFrameRate *get_singleton() {
		static SteadyFrameRate singleton;
		return &singleton;
	}

	// The rates a screen can show evenly, from its fastest down to 30, under the project's maximum (0: none).
	// (Apple, "Optimizing iPhone and iPad apps to support ProMotion displays": the iPhone also has 80 and 48.)
	static LocalVector<float> get_even_rates(float p_fastest, bool p_iphone, int p_max_fps) {
		LocalVector<float> even;
		if (p_max_fps > 0 && p_max_fps < p_fastest) {
			even.push_back(p_max_fps);
		}
		const float steps = p_iphone && p_fastest == 120.0f ? 240.0f : p_fastest;
		for (int i = 1; steps / i >= 30.0f; i++) {
			const float rate = steps / i;
			if (rate <= p_fastest && rate == Math::floor(rate) && (even.is_empty() || rate < even[even.size() - 1])) {
				even.push_back(rate);
			}
		}
		if (even.is_empty()) {
			even.push_back(p_fastest);
		}
		return even;
	}

	// None: off. True when they changed, and the rate is the fastest again.
	bool set_rates(const LocalVector<float> &p_rates) {
		MutexLock lock(mutex);
		bool same = p_rates.size() == rates.size();
		for (uint32_t i = 0; same && i < rates.size(); i++) {
			same = rates[i] == p_rates[i];
		}
		if (same) {
			return false;
		}
		rates = p_rates;
		current = 0;
		window_start = -1.0;
		retry_delay = RETRY_MIN;
		slowed_at = -RETRY_MAX;
		raised_at = -RETRY_MAX;
		held_work = 0.0;
		return true;
	}

	void frame_begin(double p_now) {
		MutexLock lock(mutex);
		begun = p_now;
		waited = 0.0;
	}

	// True when the rate changed.
	bool frame_end(double p_now) {
		MutexLock lock(mutex);
		if (rates.is_empty()) {
			return false;
		}
		if (window_start < 0.0) {
			_start_window(p_now + SETTLE);
			return false;
		}
		if (p_now < window_start) {
			return false;
		}
		cpu_busy += MAX(p_now - begun - waited, 0.0);
		frames++;
		if (p_now - window_start < WINDOW) {
			return false;
		}
		if (presented < MIN_FRAMES) {
			// Nothing to judge: a still picture, a paused app, a screen that doesn't tell when it shows a frame.
			_start_window(p_now);
			return false;
		}

		const double work = MAX(cpu_busy / frames, gpu_busy / presented) + WORK_MARGIN;
		const uint32_t before = current;
		if (current > 0 && late * 10 <= presented) {
			// Only windows at a rate that holds are compared, never one that fails: its frames can measure longer than the same
			// scene does at the slower rate after it, and the wait before the next try would start over each time.
			if (work < held_work * LIGHTER) {
				held_work = work;
				retry_delay = RETRY_MIN;
				slowed_at = -RETRY_MAX;
			} else {
				held_work = MAX(held_work, work);
			}
		}
		if (late * 10 > presented) {
			if (current + 1 < rates.size()) {
				current++;
				while (current + 1 < rates.size() && 1.0 / rates[current] < work) {
					current++;
				}
				retry_delay = p_now - raised_at < RETRY_SOON ? MIN(retry_delay * 2.0, RETRY_MAX) : RETRY_MIN;
				slowed_at = p_now;
			}
		} else if (late == 0 && p_now - slowed_at >= retry_delay) {
			for (uint32_t i = 0; i < current; i++) {
				if (1.0 / rates[i] >= work) {
					current = i;
					raised_at = p_now;
					break;
				}
			}
		}

		_start_window(current == before ? p_now : p_now + SETTLE);
		return current != before;
	}

	bool is_slowed() const {
		MutexLock lock(mutex);
		return current > 0;
	}

	float get_rate() const {
		MutexLock lock(mutex);
		return rates.is_empty() ? 0.0f : rates[current];
	}

	// How long each frame should stay on screen at least. 0 at the fastest rate, where the screen itself sets it.
	double get_minimum_duration() const {
		MutexLock lock(mutex);
		return current > 0 ? 1.0 / rates[current] : 0.0;
	}

	void add_wait(double p_seconds) {
		MutexLock lock(mutex);
		waited += p_seconds;
	}

	void add_gpu_time(double p_start, double p_end) {
		MutexLock lock(mutex);
		// (Command buffers overlap; what counts is how long the GPU had any of them.)
		gpu_busy += MAX(p_end - MAX(p_start, gpu_end), 0.0);
		gpu_end = MAX(gpu_end, p_end);
	}

	void add_presented(double p_time) {
		MutexLock lock(mutex);
		if (p_time <= 0.0 || rates.is_empty()) {
			return; // Dropped, or the system doesn't tell.
		}
		const double shown = p_time - last_presented;
		last_presented = p_time;
		if (p_time < window_start || shown <= 0.0 || shown > PAUSE) {
			return;
		}
		presented++;
		if (shown > 1.0 / rates[current] + LATE_MARGIN) {
			late++;
		}
	}
};
