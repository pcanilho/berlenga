/**************************************************************************/
/*  performance_hints_android.cpp                                         */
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

#include "performance_hints_android.h"

#include "core/string/print_string.h"
#include "core/variant/variant.h"

#include <dlfcn.h>
#include <time.h>
#include <unistd.h>

// Newer than the oldest Android the engine runs on, so looked up when it starts.
struct APerformanceHintManager;

static APerformanceHintManager *(*hint_get_manager)() = nullptr; // Android 13.
static APerformanceHintSession *(*hint_create_session)(APerformanceHintManager *, const int32_t *, size_t, int64_t) = nullptr;
static int (*hint_update_target)(APerformanceHintSession *, int64_t) = nullptr;
static int (*hint_report)(APerformanceHintSession *, int64_t) = nullptr;
static void (*hint_close_session)(APerformanceHintSession *) = nullptr;

static AWorkDuration *(*work_create)() = nullptr; // Android 15: the processor's and the GPU's time apart.
static void (*work_release)(AWorkDuration *) = nullptr;
static void (*work_set_start)(AWorkDuration *, int64_t) = nullptr;
static void (*work_set_total)(AWorkDuration *, int64_t) = nullptr;
static void (*work_set_cpu)(AWorkDuration *, int64_t) = nullptr;
static void (*work_set_gpu)(AWorkDuration *, int64_t) = nullptr;
static int (*hint_report_work)(APerformanceHintSession *, AWorkDuration *) = nullptr;

template <typename T>
static bool _find(void *p_library, const char *p_name, T &r_function) {
	r_function = reinterpret_cast<T>(dlsym(p_library, p_name));
	return r_function != nullptr;
}

static int64_t _now_nsec() {
	timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now); // The API's clock.
	return int64_t(now.tv_sec) * 1000000000 + now.tv_nsec;
}

bool PerformanceHintsAndroid::_look_up() {
	if (looked_up) {
		return supported;
	}
	looked_up = true;

	void *library = dlopen("libandroid.so", RTLD_NOW);
	if (library == nullptr) {
		return false;
	}
	supported = _find(library, "APerformanceHint_getManager", hint_get_manager) &&
			_find(library, "APerformanceHint_createSession", hint_create_session) &&
			_find(library, "APerformanceHint_updateTargetWorkDuration", hint_update_target) &&
			_find(library, "APerformanceHint_reportActualWorkDuration", hint_report) &&
			_find(library, "APerformanceHint_closeSession", hint_close_session);
	const bool parts = _find(library, "AWorkDuration_create", work_create) &&
			_find(library, "AWorkDuration_release", work_release) &&
			_find(library, "AWorkDuration_setWorkPeriodStartTimestampNanos", work_set_start) &&
			_find(library, "AWorkDuration_setActualTotalDurationNanos", work_set_total) &&
			_find(library, "AWorkDuration_setActualCpuDurationNanos", work_set_cpu) &&
			_find(library, "AWorkDuration_setActualGpuDurationNanos", work_set_gpu) &&
			_find(library, "APerformanceHint_reportActualWorkDuration2", hint_report_work);
	if (supported && parts) {
		work = work_create();
	}
	return supported;
}

void PerformanceHintsAndroid::_open_session(pid_t p_render_thread) {
	if (session != nullptr) {
		hint_close_session(session);
		session = nullptr;
	}
	APerformanceHintManager *manager = hint_get_manager();
	if (manager != nullptr) {
		const int32_t threads[2] = { main_thread, p_render_thread };
		session = hint_create_session(manager, threads, p_render_thread != 0 ? 2 : 1, target_nsec);
	}
	session_render_thread = p_render_thread;
	supported = session != nullptr; // (A phone without the service has the functions all the same.)
	print_verbose(vformat("Android performance hints: %s.", !supported ? "not on this device" : (work != nullptr ? "on, with the GPU's time" : "on")));
}

int64_t PerformanceHintsAndroid::_get_target() const {
	return longest_nsec > 0 ? MIN(target.get(), longest_nsec) : target.get();
}

void PerformanceHintsAndroid::set_frame_rate(float p_frame_rate) {
	const int64_t rate = p_frame_rate > 0.0f ? int64_t(1000000000.0 / p_frame_rate) : 0;
	if (rate == rate_nsec) {
		return;
	}
	rate_nsec = rate;
	target.reset(rate);
	if (rate == 0 && session != nullptr) {
		hint_close_session(session);
		session = nullptr;
	}
}

void PerformanceHintsAndroid::frame_begin() {
	if (rate_nsec == 0 || !_look_up()) {
		frame_start_nsec = 0;
		return;
	}
	frame_start_nsec = _now_nsec();
	MutexLock lock(mutex);
	main_thread = gettid();
	wait_nsec = 0;
}

void PerformanceHintsAndroid::frame_end() {
	if (frame_start_nsec == 0 || rate_nsec == 0) {
		return;
	}
	int64_t gpu = 0;
	int64_t wait = 0;
	pid_t thread = 0;
	{
		MutexLock lock(mutex);
		gpu = gpu_nsec;
		gpu_nsec = 0; // A frame the GPU was not timed in reports none.
		wait = wait_nsec;
		thread = render_thread != main_thread ? render_thread : 0;
	}
	const int64_t now = _now_nsec();
	// With a separate render thread the main thread also waits for that one, which nothing here times: only the GPU's time then.
	const int64_t cpu = thread == 0 ? MAX(now - frame_start_nsec - wait, int64_t(1)) : 0;
	// The processor is on the next frame while the GPU draws this one, so each has the whole frame time, and the longer of the two
	// decides whether the rate is held. Their sum would ask for the highest clocks from a project that holds it easily.
	const int64_t total = MAX(cpu, gpu);
	if (total == 0) {
		return;
	}

	target.frame(now, total, paced);
	const int64_t wanted = _get_target();
	if (session == nullptr || thread != session_render_thread) {
		target_nsec = wanted;
		_open_session(thread);
		if (session == nullptr) {
			return;
		}
	} else if (wanted != target_nsec) {
		target_nsec = wanted;
		hint_update_target(session, target_nsec);
	}

	if (work != nullptr) {
		work_set_start(work, frame_start_nsec);
		work_set_total(work, total);
		work_set_cpu(work, cpu);
		work_set_gpu(work, gpu);
		reports_failed += hint_report_work(session, work) != 0;
	} else {
		reports_failed += hint_report(session, total) != 0;
	}

	// Shows in a log that the hints run, and on what.
	reported_cpu_nsec += cpu;
	reported_gpu_nsec += gpu;
	if (++reports == REPORTS_PER_LINE) {
		print_verbose(vformat("Android performance hints: %d frames reported (%d refused), processor %.2f ms, GPU %.2f ms, of %.2f ms.", reports, reports_failed, double(reported_cpu_nsec) / reports / 1000000.0, double(reported_gpu_nsec) / reports / 1000000.0, double(target_nsec) / 1000000.0));
		reports = 0;
		reports_failed = 0;
		reported_cpu_nsec = 0;
		reported_gpu_nsec = 0;
	}
}

void PerformanceHintsAndroid::add_wait(uint64_t p_usec) {
	const pid_t thread = gettid();
	MutexLock lock(mutex);
	if (thread == main_thread) { // (A separate render thread's waits aren't the main thread's.)
		wait_nsec += int64_t(p_usec) * 1000;
	}
}

void PerformanceHintsAndroid::add_gpu_time(uint64_t p_nsec) {
	const pid_t thread = gettid();
	MutexLock lock(mutex);
	render_thread = thread;
	gpu_nsec = int64_t(p_nsec);
}

void PerformanceHintsAndroid::close() {
	if (session != nullptr) {
		hint_close_session(session);
		session = nullptr;
	}
	if (work != nullptr) {
		work_release(work);
		work = nullptr;
	}
	frame_start_nsec = 0;
	rate_nsec = 0;
}
