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

#ifdef TOOLS_ENABLED
#include "core/config/engine.h"
#include "editor/editor_node.h"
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
