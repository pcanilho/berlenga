/**************************************************************************/
/*  performance_hints_android.h                                           */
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

#include "performance_hint_target.h"

#include "core/os/mutex.h"

#include <sys/types.h>

struct AWorkDuration;
struct APerformanceHintSession;

// Android's Performance Hint API (ADPF): the time each frame took on the processor and the GPU, and the time it has. Without it the
// system sees only how busy each of them is, and a frame that waits half its time looks like light work: a Galaxy A35 drew
// one scene at 35 frames per second for a minute with its GPU at a low clock, and at 58 at the full one.
class PerformanceHintsAndroid {
	bool looked_up = false;
	bool supported = false;

	APerformanceHintSession *session = nullptr;
	AWorkDuration *work = nullptr;
	PerformanceHintTarget target;
	int64_t rate_nsec = 0; // The frame time at the rate the project is after, 0 for none.
	int64_t longest_nsec = 0;
	bool paced = true;
	int64_t target_nsec = 0; // What the session was last told.
	int64_t frame_start_nsec = 0;

	static constexpr int REPORTS_PER_LINE = 1000;
	int reports = 0;
	int reports_failed = 0;
	int64_t reported_cpu_nsec = 0;
	int64_t reported_gpu_nsec = 0;

	Mutex mutex; // For what the render thread adds.
	pid_t main_thread = 0;
	pid_t render_thread = 0;
	int64_t gpu_nsec = 0;
	int64_t wait_nsec = 0;

	pid_t session_render_thread = 0;

	bool _look_up();
	void _open_session(pid_t p_render_thread);
	int64_t _get_target() const;

public:
	// The frames a second the project is after. 0: none in particular, no hints.
	void set_frame_rate(float p_frame_rate);
	// p_paced: frames wait for the screen. p_longest_nsec: never ask for a longer frame than this, 0 for no limit.
	void set_limits(bool p_paced, int64_t p_longest_nsec) {
		paced = p_paced;
		longest_nsec = p_longest_nsec;
	}

	void frame_begin();
	void frame_end();

	// Time the frame spent waiting: for the GPU, for the screen or for its turn. Not work.
	void add_wait(uint64_t p_usec);
	// Of a frame the GPU has finished. Called on the thread that renders.
	void add_gpu_time(uint64_t p_nsec);

	void close();

	~PerformanceHintsAndroid() { close(); }
};
