/**************************************************************************/
/*  compute_kit_rd.cpp                                                    */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "compute_kit_rd.h"

#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "servers/rendering/rendering_server.h"

ComputeKitRD::Counts ComputeKitRD::counts;

// A .glsl file for RDShaderFile as ShaderRD wants it: the stage's text without its marker, and the place for the
// defines after #version.
static CharString _stage_source(const char *p_code, const char *p_params) {
	String code = String::utf8(p_code).replace_first("#[compute]", "");
	if (p_params != nullptr) {
		code = code.replace("@PARAMS@", String::utf8(p_params));
	}
	const int version = code.find("#version");
	ERR_FAIL_COND_V(version < 0, CharString());
	const int line_end = code.find_char('\n', version);
	return (code.substr(version, line_end - version) + "\n\n#VERSION_DEFINES\n" + code.substr(line_end)).utf8();
}

ComputeKitRD::PassShader::PassShader(const Source &p_source) {
	source = _stage_source(p_source.code, p_source.params);
	setup(nullptr, nullptr, source.get_data(), p_source.name);
	Vector<String> variants;
	variants.push_back("");
	initialize(variants);
}

LocalVector<ComputeKitRD *> &ComputeKitRD::_kits() {
	static LocalVector<ComputeKitRD *> kits; // static kits register from any translation unit
	return kits;
}

ComputeKitRD::ComputeKitRD(const char *p_name, const Source *p_sources, uint32_t p_count) :
		name(p_name), sources(p_sources), count(p_count) {
	passes = memnew_arr(Pass, count);
	for (uint32_t i = 0; i < count; i++) {
		passes[i].kit = this;
		passes[i].index = i;
	}
	_kits().push_back(this);
}

ComputeKitRD::~ComputeKitRD() {
	_kits().erase(this);
	memdelete_arr(passes);
}

// Under mutex.
void ComputeKitRD::_make_shader(Pass &p_pass) {
	if (p_pass.shader_rd == nullptr) {
		p_pass.shader_rd = memnew(PassShader(sources[p_pass.index]));
		p_pass.version = p_pass.shader_rd->version_create();
	}
}

void ComputeKitRD::_compile_task(void *p_pass) {
	Pass *pass = static_cast<Pass *>(p_pass);
	pass->kit->_compile(*pass);
}

void ComputeKitRD::_compile(Pass &p_pass) {
	{
		MutexLock lock(mutex);
		_make_shader(p_pass);
	}
	p_pass.shader = p_pass.shader_rd->version_get_shader(p_pass.version, 0);
	if (p_pass.shader.is_valid()) {
		p_pass.pipeline = RD::get_singleton()->compute_pipeline_create(p_pass.shader);
	}
	const bool ok = p_pass.pipeline.is_valid();
	if (!ok) {
		ERR_PRINT(vformat("%s: the compute pass \"%s\" failed to compile.", name, sources[p_pass.index].name));
	}
	{
		MutexLock lock(counts_mutex);
		counts.compiled++;
		counts.pending--;
		counts.on_workers += WorkerThreadPool::get_singleton()->get_caller_task_id() != WorkerThreadPool::INVALID_TASK_ID ? 1 : 0;
	}
	{
		MutexLock lock(done_mutex);
		p_pass.state.store(ok ? STATE_READY : STATE_FAILED, std::memory_order_release);
		done_cond.notify_all();
	}
	LocalVector<Callable> calls;
	{
		MutexLock lock(mutex);
		for (uint32_t i = 0; i < waiting.size();) {
			if (is_ready(waiting[i].passes)) {
				calls.push_back(waiting[i].callable);
				waiting.remove_at(i);
			} else {
				i++;
			}
		}
	}
	for (const Callable &call : calls) {
		call.call();
	}
}

void ComputeKitRD::start(uint64_t p_passes) {
	if (RD::get_singleton() == nullptr) {
		return;
	}
	MutexLock lock(mutex);
	for (uint32_t i = 0; i < count; i++) {
		if (!(p_passes & (uint64_t(1) << i))) {
			continue;
		}
		Pass &pass = passes[i];
		if (pass.state.load(std::memory_order_acquire) != STATE_IDLE) {
			MutexLock counts_lock(counts_mutex);
			counts.reused++;
			continue;
		}
		pass.state.store(STATE_COMPILING, std::memory_order_release);
		{
			MutexLock counts_lock(counts_mutex);
			counts.pending++;
		}
		pass.task = WorkerThreadPool::get_singleton()->add_native_task(&ComputeKitRD::_compile_task, &pass, false, "ComputeKit");
	}
}

bool ComputeKitRD::is_ready(uint64_t p_passes) const {
	for (uint32_t i = 0; i < count; i++) {
		if ((p_passes & (uint64_t(1) << i)) && passes[i].state.load(std::memory_order_acquire) < STATE_READY) {
			return false;
		}
	}
	return true;
}

bool ComputeKitRD::wait(uint64_t p_passes) {
	if (RD::get_singleton() == nullptr) {
		return false;
	}
	start(p_passes);
	if (!is_ready(p_passes)) {
		const uint64_t from = OS::get_singleton()->get_ticks_usec();
		for (uint32_t i = 0; i < count; i++) {
			if (!(p_passes & (uint64_t(1) << i))) {
				continue;
			}
			// Waiting on the task lets this thread run it, if no worker has taken it up yet.
			WorkerThreadPool::TaskID task;
			{
				MutexLock lock(mutex);
				task = passes[i].task;
				passes[i].task = WorkerThreadPool::INVALID_TASK_ID;
			}
			if (task != WorkerThreadPool::INVALID_TASK_ID && WorkerThreadPool::get_singleton()->wait_for_task_completion(task) != OK) {
				MutexLock lock(mutex);
				passes[i].task = task; // a pool thread may not wait for an older task; free_passes() collects it
			}
			MutexLock lock(done_mutex);
			while (passes[i].state.load(std::memory_order_acquire) < STATE_READY) {
				done_cond.wait(lock);
			}
		}
		MutexLock lock(counts_mutex);
		counts.waits++;
		counts.wait_usec += OS::get_singleton()->get_ticks_usec() - from;
	}
	for (uint32_t i = 0; i < count; i++) {
		if ((p_passes & (uint64_t(1) << i)) && passes[i].state.load(std::memory_order_acquire) != STATE_READY) {
			return false;
		}
	}
	return true;
}

void ComputeKitRD::when_ready(uint64_t p_passes, const Callable &p_callable) {
	start(p_passes);
	{
		MutexLock lock(mutex);
		if (!is_ready(p_passes)) {
			waiting.push_back({ p_passes, p_callable });
			return;
		}
	}
	p_callable.call();
}

RID ComputeKitRD::get_shader(uint32_t p_pass) const {
	ERR_FAIL_UNSIGNED_INDEX_V(p_pass, count, RID());
	return passes[p_pass].state.load(std::memory_order_acquire) == STATE_READY ? passes[p_pass].shader : RID();
}

RID ComputeKitRD::get_pipeline(uint32_t p_pass) const {
	ERR_FAIL_UNSIGNED_INDEX_V(p_pass, count, RID());
	return passes[p_pass].state.load(std::memory_order_acquire) == STATE_READY ? passes[p_pass].pipeline : RID();
}

void ComputeKitRD::free_passes() {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (rs == nullptr) {
		_free_passes();
		return;
	}
	rs->call_on_render_thread(callable_mp_static(&ComputeKitRD::_rt_free_passes).bind((uint64_t)this)); // free_rid() is that thread's
	rs->sync();
}

void ComputeKitRD::_rt_free_passes(uint64_t p_kit) {
	reinterpret_cast<ComputeKitRD *>(p_kit)->_free_passes();
}

void ComputeKitRD::_free_passes() {
	for (uint32_t i = 0; i < count; i++) {
		Pass &pass = passes[i];
		if (pass.task != WorkerThreadPool::INVALID_TASK_ID) {
			WorkerThreadPool::get_singleton()->wait_for_task_completion(pass.task);
			pass.task = WorkerThreadPool::INVALID_TASK_ID;
		}
		if (pass.pipeline.is_valid() && RD::get_singleton() != nullptr) {
			RD::get_singleton()->free_rid(pass.pipeline);
		}
		pass.pipeline = RID();
		pass.shader = RID(); // the version's
		if (pass.shader_rd != nullptr) {
			pass.shader_rd->version_free(pass.version);
			memdelete(pass.shader_rd);
			pass.shader_rd = nullptr;
			pass.version = RID();
		}
		pass.state.store(STATE_IDLE, std::memory_order_release);
	}
	MutexLock lock(mutex);
	waiting.clear();
}

void ComputeKitRD::make_all_shaders() {
	if (RD::get_singleton() == nullptr) {
		return;
	}
	for (ComputeKitRD *kit : _kits()) {
		MutexLock lock(kit->mutex);
		for (uint32_t i = 0; i < kit->count; i++) {
			kit->_make_shader(kit->passes[i]);
		}
	}
}

ComputeKitRD::Counts ComputeKitRD::get_counts() {
	MutexLock lock(counts_mutex);
	return counts;
}
