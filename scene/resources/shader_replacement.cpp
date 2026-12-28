/**************************************************************************/
/*  shader_replacement.cpp                                                */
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

#include "shader_replacement.h"

#include "core/config/engine.h"
#include "core/object/callable_mp.h"
#include "core/object/message_queue.h"
#include "core/os/os.h"
#include "scene/resources/shader.h"
#include "servers/rendering/rendering_compile_counters.h"
#include "servers/rendering/rendering_server.h"

LocalVector<Ref<ShaderReplacement>> ShaderReplacement::running;
BinaryMutex ShaderReplacement::running_mutex;
SafeFlag ShaderReplacement::closing;
SafeNumeric<uint32_t> ShaderReplacement::in_flight;

bool ShaderReplacement::is_wanted() {
	return Engine::get_singleton()->get_write_movie_path().is_empty();
}

void ShaderReplacement::add(const Ref<Shader> &p_shader, RID p_replaced, const String &p_code) {
	ERR_FAIL_COND(p_shader.is_null());
	ERR_FAIL_COND_MSG(task != WorkerThreadPool::INVALID_TASK_ID, "Already started.");
	Item item;
	item.shader = p_shader;
	item.code = p_code;
	item.replaced = p_replaced;
	items.push_back(item);
}

void ShaderReplacement::add_for_mesh(const Ref<Shader> &p_shader, const Ref<Mesh> &p_mesh, bool p_traced, const String &p_code) {
	ERR_FAIL_COND(p_mesh.is_null());
	add(p_shader, RID(), p_code);
	items[items.size() - 1].mesh = p_mesh;
	items[items.size() - 1].traced = p_traced;
}

void ShaderReplacement::start(const Callable &p_ready) {
	ERR_FAIL_COND_MSG(task != WorkerThreadPool::INVALID_TASK_ID, "Already started.");
	ready = p_ready;
	pending = true;
	rendering_shader_replacements_pending.increment(); // The picture is not final until the switch.
	in_flight.increment();
	{
		MutexLock lock(running_mutex);
		running.push_back(Ref<ShaderReplacement>(this));
	}
	task = WorkerThreadPool::get_singleton()->add_template_task(this, &ShaderReplacement::_run, Ref<ShaderReplacement>(this), false, SNAME("ShaderReplacement"));
}

void ShaderReplacement::_run(Ref<ShaderReplacement> p_self) {
	for (Item &item : items) {
		if (closing.is_set()) {
			break; // Nothing is drawn any more.
		}
		if (!item.code.is_empty()) {
			item.shader->set_code(item.code);
		}
		item.shader->get_rid(); // Translates it, and starts its compiles on other workers.
	}
	// Bound, so this lives until then even if its owner let go of it.
	MessageQueue::get_main_singleton()->push_callable(callable_mp(this, &ShaderReplacement::_compiled), p_self);
}

void ShaderReplacement::_compiled(const Ref<ShaderReplacement> &p_self) {
	WorkerThreadPool::get_singleton()->wait_for_task_completion(task); // Over but for its last line.
	in_flight.decrement();
	if (closing.is_set()) {
		cancel();
		_over();
		return;
	}
	// Cancelled or not: a cancelled one waits here for its compiles, and asks for no pipelines (nothing to replace).
	RenderingServer *rs = RenderingServer::get_singleton();
	waiting = items.size();
	for (const Item &item : items) {
		if (!pending) {
			rs->shader_prepare_replacement(item.shader->get_rid(), RID(), callable_mp(this, &ShaderReplacement::_item_ready));
		} else if (item.mesh.is_valid()) {
			rs->shader_prepare_for_mesh(item.shader->get_rid(), item.mesh->get_rid(), item.traced, callable_mp(this, &ShaderReplacement::_item_ready));
		} else {
			rs->shader_prepare_replacement(item.shader->get_rid(), item.replaced, callable_mp(this, &ShaderReplacement::_item_ready));
		}
	}
	if (items.is_empty()) {
		waiting = 1;
		_item_ready();
	}
}

void ShaderReplacement::_item_ready() {
	if (--waiting > 0) {
		return;
	}
	const Ref<ShaderReplacement> self(this); // The owner may let go of it in its callback.
	_over();
	const bool wanted = pending && get_reference_count() > 1;
	const Callable callback = ready;
	cancel();
	if (wanted) {
		callback.call();
	}
}

void ShaderReplacement::_over() {
	MutexLock lock(running_mutex); // The caller holds a reference, so this frees nothing.
	const int64_t index = running.find(Ref<ShaderReplacement>(this));
	if (index >= 0) {
		running.remove_at_unordered(index);
	}
}

void ShaderReplacement::cancel() {
	if (!pending) {
		return;
	}
	pending = false;
	ready = Callable();
	rendering_shader_replacements_pending.decrement();
}

Ref<Shader> ShaderReplacement::get_shader(uint32_t p_index) const {
	ERR_FAIL_UNSIGNED_INDEX_V(p_index, items.size(), Ref<Shader>());
	return items[p_index].shader;
}

void ShaderReplacement::finish() {
	closing.set();
	while (in_flight.get() > 0) {
		RenderingServer::get_singleton()->sync(); // What a worker asked the server for and waits on.
		MessageQueue::get_main_singleton()->flush(); // Their _compiled(), which lets go of the shaders.
		if (in_flight.get() > 0) {
			OS::get_singleton()->delay_usec(500);
		}
	}
	LocalVector<Ref<ShaderReplacement>> left;
	{
		MutexLock lock(running_mutex);
		SWAP(left, running);
	}
	for (const Ref<ShaderReplacement> &replacement : left) {
		replacement->cancel();
	}
	// Freeing them may wait here.
}

ShaderReplacement::~ShaderReplacement() {
	cancel();
}
