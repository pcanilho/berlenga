/**************************************************************************/
/*  world_progress.cpp                                                    */
/**************************************************************************/
/*                         This file is part of:                          */
/*                                BERLENGA                                */
/*                      https://berlenga.canilho.net                      */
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


#include "world_progress.h"

#include "core/object/message_queue.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "scene/main/node.h"
#include "scene/main/scene_tree.h"
#include "servers/rendering/rendering_server.h"

#ifdef TOOLS_ENABLED
#include "core/config/engine.h"
#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "editor/editor_node.h"
#include "editor/gui/progress_dialog.h"
#endif

#include <atomic>
#include <thread>

#if defined(TOOLS_ENABLED) && defined(__linux__)
#include <execinfo.h>
#include <pthread.h>
#include <signal.h>
#define WORLD_FREEZE_SAMPLES
#endif

namespace {
WorldProgress *innermost = nullptr;
int shown_count = 0;
uint32_t serial = 0;
} //namespace

WorldProgress::WorldProgress(const char *p_task, const String &p_label, int p_steps) {
	label = p_label;
	steps = MAX(p_steps, 1);
	start = OS::get_singleton()->get_ticks_usec();
#ifdef TOOLS_ENABLED
	live = Engine::get_singleton()->is_editor_hint() && Thread::is_main_thread() && EditorNode::get_singleton() && !MessageQueue::get_singleton()->is_flushing();
#endif
	if (!live) {
		return;
	}
	task = vformat("world_%s_%d", p_task, serial++);
	outer = innermost;
	innermost = this;
}

WorldProgress::~WorldProgress() {
	if (!live) {
		return;
	}
	innermost = outer;
#ifdef TOOLS_ENABLED
	if (shown) {
		print_verbose(vformat("WorldProgress: %s done in %d ms.", label, int((OS::get_singleton()->get_ticks_usec() - start) / 1000)));
		EditorNode::progress_end_task(task);
		shown_count--;
		Node *root = EditorNode::get_singleton() ? EditorNode::get_singleton()->get_edited_scene() : nullptr;
		if (root && paused_mode >= 0) {
			root->set_process_mode(Node::ProcessMode(paused_mode));
		}
	}
#endif
}

void WorldProgress::_show() {
#ifdef TOOLS_ENABLED
	shown = true;
	shown_count++;
	// The edited scene waits while the dialog's frames are drawn: nothing there reads a world half made.
	Node *root = EditorNode::get_singleton()->get_edited_scene();
	if (root && root->get_process_mode() != Node::PROCESS_MODE_DISABLED) {
		paused_mode = int(root->get_process_mode());
		root->set_process_mode(Node::PROCESS_MODE_DISABLED);
	}
	EditorNode::progress_add_task(task, label, steps);
	print_verbose(vformat("WorldProgress: %s shown after %d ms.", label, int((OS::get_singleton()->get_ticks_usec() - start) / 1000)));
#endif
}

void WorldProgress::step(const String &p_state, int p_step) {
	at = p_step < 0 ? at + 1 : p_step;
	if (!live) {
		return;
	}
	if (outer) {
		// Nested: the outer step's stage names this one.
		outer->step(label + ": " + p_state, outer->at);
		return;
	}
#ifdef TOOLS_ENABLED
	if (!shown) {
		if (!show_at_once && OS::get_singleton()->get_ticks_usec() - start < 500000) {
			return; // short steps show nothing
		}
		_show();
		last_stage = p_state.get_slicec(':', 0);
		print_verbose(vformat("WorldProgress: %s at %s.", label, p_state));
		EditorNode::progress_task_step(task, p_state, MIN(at, steps), true);
		return;
	}
	// A new stage always shows (it may run long); steps within a stage at most every 0.2 s.
	const String stage = p_state.get_slicec(':', 0);
	const bool new_stage = stage != last_stage;
	last_stage = stage;
	EditorNode::progress_task_step(task, p_state, MIN(at, steps), new_stage);
#endif
}

bool WorldProgress::is_busy() {
	return innermost != nullptr;
}

void WorldProgress::show_now(const String &p_state) {
	if (!live || outer || shown) {
		step(p_state);
		return;
	}
	show_at_once = true;
	step(p_state);
}

void WorldProgress::call_soon(const Callable &p_callable) {
#ifdef TOOLS_ENABLED
	SceneTree *tree = SceneTree::get_singleton();
	if (Engine::get_singleton()->is_editor_hint() && tree) {
		if (!tree->is_connected(SNAME("process_frame"), p_callable)) {
			tree->connect(SNAME("process_frame"), p_callable, Object::CONNECT_ONE_SHOT);
		}
		return;
	}
#endif
	p_callable.call_deferred();
}

void WorldProgress::set_background(const char *p_task, const String &p_label, int p_done, int p_total) {
#ifdef TOOLS_ENABLED
	if (!Engine::get_singleton()->is_editor_hint() || !Thread::is_main_thread() || !EditorNode::get_singleton()) {
		return;
	}
	// Per task: whether it is in the status bar (the bar's own list is not exposed).
	static HashMap<String, int> open;
	const String key = p_task;
	if (p_total <= 0 || p_done >= p_total) {
		if (open.has(key)) {
			EditorNode::progress_end_task_bg(key);
			open.erase(key);
		}
		return;
	}
	if (!open.has(key) || open[key] != p_total) {
		if (open.has(key)) {
			EditorNode::progress_end_task_bg(key);
		}
		EditorNode::progress_add_task_bg(key, p_label, p_total);
		open[key] = p_total;
	}
	EditorNode::progress_task_step_bg(key, p_done);
#endif
}

/* Silent freeze watch */

namespace {
std::atomic<uint64_t> freeze_beat{ 0 }; // usec of the main thread's last frame
std::atomic<bool> freeze_drawing{ false }; // inside the RenderingServer's draw: not sampled
bool freeze_dialog_was_up = false; // main thread only, like everything below
uint64_t freeze_draw_start = 0;
uint64_t freeze_draw_us = 0; // drawing time since the last frame: the GPU's, not a freeze in the editor's code
std::atomic<bool> freeze_watching{ false };
int freeze_count = 0;
String freeze_log;

#ifdef WORLD_FREEZE_SAMPLES
constexpr int FREEZE_DEPTH = 40;
constexpr int FREEZE_SAMPLES = 512;
void *freeze_frames[FREEZE_SAMPLES][FREEZE_DEPTH];
int freeze_depth[FREEZE_SAMPLES];
std::atomic<int> freeze_taken{ 0 };
pthread_t freeze_main;
constexpr int FREEZE_SIGNAL = 40; // SIGRTMIN + a few: unused by the engine

// In the main thread, interrupted: its stack now.
void freeze_sample(int) {
	const int i = freeze_taken.load(std::memory_order_relaxed);
	if (i < FREEZE_SAMPLES) {
		freeze_depth[i] = backtrace(freeze_frames[i], FREEZE_DEPTH);
		freeze_taken.store(i + 1, std::memory_order_release);
	}
}
#endif

bool freeze_dialog_up() {
#ifdef TOOLS_ENABLED
	if (shown_count > 0) {
		return true;
	}
	const ProgressDialog *pd = ProgressDialog::get_singleton();
	return pd && pd->is_visible();
#else
	return false;
#endif
}

void freeze_draw_begin() {
	freeze_draw_start = OS::get_singleton()->get_ticks_usec();
	freeze_drawing.store(true);
}

void freeze_draw_end() {
	freeze_drawing.store(false);
	if (freeze_draw_start) {
		freeze_draw_us += OS::get_singleton()->get_ticks_usec() - freeze_draw_start;
		freeze_draw_start = 0;
	}
}

// Each editor frame (process_frame): report the stall that ended, if it was silent.
void freeze_frame() {
	const uint64_t now = OS::get_singleton()->get_ticks_usec();
	const uint64_t last = freeze_beat.exchange(now);
	const bool up = freeze_dialog_up();
	const bool covered = up || freeze_dialog_was_up;
	freeze_dialog_was_up = up;
	const uint64_t drawn = freeze_draw_us;
	freeze_draw_us = 0;
	const int ms = (last && now - last > drawn) ? int((now - last - drawn) / 1000) : 0;
#ifdef WORLD_FREEZE_SAMPLES
	const int taken = freeze_taken.exchange(0);
#endif
	if (ms < 500 || covered) {
		return;
	}
	freeze_count++;
	WARN_PRINT(vformat("Silent editor freeze: %d ms of work (drawing left out) with no progress shown (freeze %d).", ms, freeze_count));
#ifdef WORLD_FREEZE_SAMPLES
	if (taken > 0 && !freeze_log.is_empty()) {
		Ref<FileAccess> f = FileAccess::open(freeze_log, FileAccess::READ_WRITE);
		if (f.is_null()) {
			f = FileAccess::open(freeze_log, FileAccess::WRITE);
		}
		if (f.is_valid()) {
			f->seek_end();
			f->store_line(vformat("FREEZE %d ms=%d samples=%d", freeze_count, ms, taken));
			for (int i = 0; i < taken; i++) {
				char **names = backtrace_symbols(freeze_frames[i], freeze_depth[i]);
				String line = "S";
				for (int d = 2; d < freeze_depth[i] && names; d++) { // past the handler and the signal frame
					line += " " + String(names[d]);
				}
				free(names);
				f->store_line(line);
			}
		}
	}
#endif
}

void freeze_watchdog() {
	while (freeze_watching.load()) {
		std::this_thread::sleep_for(std::chrono::milliseconds(50));
		const uint64_t last = freeze_beat.load();
		if (!last) {
			continue;
		}
#ifdef WORLD_FREEZE_SAMPLES
		if (!freeze_log.is_empty() && OS::get_singleton()->get_ticks_usec() - last > 450000 && !freeze_drawing.load()) {
			pthread_kill(freeze_main, FREEZE_SIGNAL);
		}
#endif
	}
}
} //namespace

void WorldProgress::start_freeze_watch() {
#ifdef TOOLS_ENABLED
	const String env = OS::get_singleton()->get_environment("BERLENGA_FREEZE_WATCH");
	if (env.is_empty() || freeze_watching.load() || !SceneTree::get_singleton()) {
		return;
	}
	freeze_log = (env == "1") ? String() : env;
#ifdef WORLD_FREEZE_SAMPLES
	freeze_main = pthread_self();
	struct sigaction sa = {};
	sa.sa_handler = freeze_sample;
	sa.sa_flags = SA_RESTART;
	sigemptyset(&sa.sa_mask);
	sigaction(FREEZE_SIGNAL, &sa, nullptr);
	void *warm[4];
	backtrace(warm, 4); // loads the unwinder now, not inside the handler
#endif
	SceneTree::get_singleton()->connect(SNAME("process_frame"), callable_mp_static(&freeze_frame));
	RS::get_singleton()->connect(SNAME("frame_pre_draw"), callable_mp_static(&freeze_draw_begin));
	RS::get_singleton()->connect(SNAME("frame_post_draw"), callable_mp_static(&freeze_draw_end));
	freeze_watching.store(true);
	std::thread(freeze_watchdog).detach();
	print_line(vformat("WorldProgress: watching for silent editor freezes%s.", freeze_log.is_empty() ? String() : " (stack samples in " + freeze_log + ")"));
#endif
}

