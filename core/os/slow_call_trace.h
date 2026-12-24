/**************************************************************************/
/*  slow_call_trace.h                                                     */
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

#include "core/typedefs.h"

#include "core/string/ustring.h"

#include <cstdint>

// Slow call trace, the server side of the slow tick trace (BERLENGA_SLOW_TICK_MS, see SceneTree).
//
// With the rendering server's "Safe" thread model, a RenderingServer or PhysicsServer call made from a node runs
// inline on the main thread: an upload that fills the RenderingDevice staging buffer, a synchronous readback or a
// pipeline build lands in that node's physics or process step, and only on a real GPU (headless runs a dummy
// server, so the same step is short there). This names it: the outermost server call in flight on a thread, the
// time spent inside server calls and the time spent waiting on GPU fences outside the frame's own pacing, per
// thread, plus the slowest server calls of the main thread's current step. Off (the default) costs one branch on a
// global per server call.
class SlowCallTrace {
public:
	static constexpr int TOP = 6;
	struct Call {
		const char *name = nullptr;
		uint64_t usec = 0;
		uint32_t count = 0;
	};

	static inline bool enabled = false;
	static inline uint64_t gpu_wait_print_usec = 2000; // RD STALL lines for waits at least this long

	static thread_local const char *current; // outermost server call in flight on this thread, or nullptr
	static thread_local uint64_t server_usec; // time inside outermost server calls on this thread
	static thread_local uint64_t gpu_wait_usec; // fence waits outside frame pacing on this thread
	// The node whose step is running on the main thread (set by SceneTree), named in GPU WAIT lines: a module that
	// calls RenderingDevice directly makes no server call to name.
	static inline uint64_t owner_id = 0; // ObjectID of that node, 0 for none
	static inline String (*owner_name)(uint64_t p_id) = nullptr;

	static void enable_from_environment();
	// Main thread: the slowest calls of the current step, cleared by begin_step().
	static void begin_step();
	static void note_call(const char *p_name, uint64_t p_usec);
	// A command another thread queued (CommandQueueMT) ran in p_usec: the first server call after it pays for it, whatever
	// that call is, so the long ones get a QUEUED CALL line with their own name.
	static void note_queued_call(const char *p_name, const char *p_payer, uint64_t p_usec);
	// Bytes copied into the RenderingDevice's staging memory, by server call and node: a ring that many frames share, so one
	// frame's large uploads make a later, small one wait for the card (GPU WAIT). frame_uploads_done() prints the frame's.
	static void note_upload(uint64_t p_bytes);
	static void frame_uploads_done();
	static const Call *get_top_calls(); // TOP entries, slowest first after sort_top()
	static void sort_top();
};

class SlowCallScope {
	const char *name = nullptr;
	uint64_t begin = 0;

	void _begin(const char *p_name);
	void _end();

public:
	_FORCE_INLINE_ SlowCallScope(const char *p_name) {
		if (unlikely(SlowCallTrace::enabled)) {
			_begin(p_name);
		}
	}
	_FORCE_INLINE_ ~SlowCallScope() {
		if (unlikely(name != nullptr)) {
			_end();
		}
	}
};

// Fence waits outside the frame's own pacing (RenderingDevice): add the wait to this thread's total and print the
// long ones with their reason and the server call in flight.
class SlowGpuWait {
	const char *reason = nullptr;
	uint64_t begin = 0;
	uint64_t bytes = 0;

public:
	_FORCE_INLINE_ SlowGpuWait(const char *p_reason, uint64_t p_bytes = 0) {
		if (unlikely(SlowCallTrace::enabled)) {
			_begin(p_reason, p_bytes);
		}
	}
	_FORCE_INLINE_ ~SlowGpuWait() {
		if (unlikely(reason != nullptr)) {
			_end();
		}
	}
	void _begin(const char *p_reason, uint64_t p_bytes);
	void _end();
};

#define SERVER_CALL_TRACE(m_name) SlowCallScope _slow_call_scope(m_name);
