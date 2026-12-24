/**************************************************************************/
/*  slow_call_trace.cpp                                                   */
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

#include "slow_call_trace.h"

#include "core/os/mutex.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "core/string/print_string.h"
#include "core/string/ustring.h"
#include "core/templates/hash_map.h"
#include "core/variant/variant.h"

thread_local const char *SlowCallTrace::current = nullptr;
thread_local uint64_t SlowCallTrace::server_usec = 0;
thread_local uint64_t SlowCallTrace::gpu_wait_usec = 0;

static SlowCallTrace::Call slow_call_top[SlowCallTrace::TOP];

// A second's worth of lines of one kind. A limit for the whole run was used up while the scene loaded (2,000 reads of
// meshes and textures), so the frames to look at printed nothing.
struct SlowCallLines {
	static constexpr uint32_t PER_SECOND = 40;
	const char *kind;
	Mutex mutex;
	uint64_t second = 0;
	uint32_t count = 0;

	bool take() {
		MutexLock lock(mutex);
		const uint64_t now = OS::get_singleton()->get_ticks_usec() / 1000000;
		if (now != second) {
			if (count > PER_SECOND) {
				print_line(vformat("%s: %d more in second %d", kind, count - PER_SECOND, second));
			}
			second = now;
			count = 0;
		}
		return ++count <= PER_SECOND;
	}
};

static SlowCallLines slow_gpu_wait_lines{ "GPU WAIT" };
static SlowCallLines slow_queued_call_lines{ "QUEUED CALL" };
static SlowCallLines slow_upload_lines{ "UPLOADS" };

void SlowCallTrace::enable_from_environment() {
	OS *os = OS::get_singleton();
	// Either variable turns it on: BERLENGA_GPU_WAIT_MS set alone used to be ignored in silence.
	if (os == nullptr || (!os->has_environment("BERLENGA_SLOW_TICK_MS") && !os->has_environment("BERLENGA_GPU_WAIT_MS"))) {
		return;
	}
	enabled = true;
	if (os->has_environment("BERLENGA_GPU_WAIT_MS")) {
		gpu_wait_print_usec = (uint64_t)MAX(os->get_environment("BERLENGA_GPU_WAIT_MS").to_float() * 1000.0, 1.0);
	}
}

void SlowCallTrace::begin_step() {
	for (int i = 0; i < TOP; i++) {
		slow_call_top[i] = Call();
	}
}

void SlowCallTrace::note_call(const char *p_name, uint64_t p_usec) {
	// Same name: add to it (names are string literals, one pointer per call site's macro).
	int free_slot = -1;
	int min_slot = 0;
	for (int i = 0; i < TOP; i++) {
		if (slow_call_top[i].name == p_name) {
			slow_call_top[i].usec += p_usec;
			slow_call_top[i].count++;
			return;
		}
		if (slow_call_top[i].name == nullptr) {
			if (free_slot < 0) {
				free_slot = i;
			}
		} else if (slow_call_top[i].usec < slow_call_top[min_slot].usec) {
			min_slot = i;
		}
	}
	const int slot = free_slot >= 0 ? free_slot : min_slot;
	if (free_slot < 0 && slow_call_top[slot].usec >= p_usec) {
		return;
	}
	slow_call_top[slot].name = p_name;
	slow_call_top[slot].usec = p_usec;
	slow_call_top[slot].count = 1;
}

void SlowCallTrace::note_queued_call(const char *p_name, const char *p_payer, uint64_t p_usec) {
	if (p_usec < gpu_wait_print_usec) {
		return;
	}
	if (p_name == nullptr && !Thread::is_main_thread()) {
		return; // A render thread of its own gets the whole frame as such a command.
	}
	if (!slow_queued_call_lines.take()) {
		return;
	}
	print_line(vformat("QUEUED CALL %.1f ms: %s, run by %s, %s thread", p_usec / 1000.0, p_name ? p_name : "no server call",
			p_payer ? p_payer : "the queue's own flush", Thread::is_main_thread() ? "main" : "other"));
}

// The render thread's alone.
static HashMap<String, uint64_t> frame_uploads;
static uint64_t frame_uploads_total = 0;

void SlowCallTrace::note_upload(uint64_t p_bytes) {
	String who = current != nullptr ? String(current) : String("no server call");
	if (Thread::is_main_thread() && owner_id != 0 && owner_name != nullptr) {
		who += " in " + owner_name(owner_id);
	}
	frame_uploads[who] += p_bytes;
	frame_uploads_total += p_bytes;
}

void SlowCallTrace::frame_uploads_done() {
	constexpr uint64_t LARGE = 8 * 1024 * 1024;
	if (frame_uploads_total >= LARGE && slow_upload_lines.take()) {
		String line = vformat("UPLOADS %.1f MB in a frame:", frame_uploads_total / (1024.0 * 1024.0));
		for (const KeyValue<String, uint64_t> &E : frame_uploads) {
			if (E.value * 20 >= frame_uploads_total) {
				line += vformat(" [%s %.1f]", E.key, E.value / (1024.0 * 1024.0));
			}
		}
		print_line(line);
	}
	frame_uploads.clear();
	frame_uploads_total = 0;
}

void SlowCallTrace::sort_top() {
	for (int i = 1; i < TOP; i++) {
		for (int j = i; j > 0 && slow_call_top[j].usec > slow_call_top[j - 1].usec; j--) {
			SWAP(slow_call_top[j], slow_call_top[j - 1]);
		}
	}
}

const SlowCallTrace::Call *SlowCallTrace::get_top_calls() {
	return slow_call_top;
}

void SlowCallScope::_begin(const char *p_name) {
	if (SlowCallTrace::current != nullptr) {
		return; // nested: the outermost call owns the time
	}
	SlowCallTrace::current = p_name;
	name = p_name;
	begin = OS::get_singleton()->get_ticks_usec();
}

void SlowCallScope::_end() {
	const uint64_t usec = OS::get_singleton()->get_ticks_usec() - begin;
	SlowCallTrace::current = nullptr;
	SlowCallTrace::server_usec += usec;
	if (usec >= 100 && Thread::is_main_thread()) {
		SlowCallTrace::note_call(name, usec);
	}
}

void SlowGpuWait::_begin(const char *p_reason, uint64_t p_bytes) {
	reason = p_reason;
	bytes = p_bytes;
	begin = OS::get_singleton()->get_ticks_usec();
}

void SlowGpuWait::_end() {
	const uint64_t usec = OS::get_singleton()->get_ticks_usec() - begin;
	SlowCallTrace::gpu_wait_usec += usec;
	if (usec < SlowCallTrace::gpu_wait_print_usec || !slow_gpu_wait_lines.take()) {
		return;
	}
	const char *call = SlowCallTrace::current != nullptr ? SlowCallTrace::current : "no server call";
	const bool main = Thread::is_main_thread();
	String line = vformat("GPU WAIT %.1f ms: %s, in %s, %s thread", usec / 1000.0, reason, call, main ? "main" : "other");
	if (main && SlowCallTrace::owner_id != 0 && SlowCallTrace::owner_name != nullptr) {
		line += ", node " + SlowCallTrace::owner_name(SlowCallTrace::owner_id);
	}
	if (bytes > 0) {
		line += vformat(" (%.1f MB)", bytes / (1024.0 * 1024.0));
	}
	print_line(line);
}
