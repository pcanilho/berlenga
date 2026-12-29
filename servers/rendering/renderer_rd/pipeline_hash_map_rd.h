/**************************************************************************/
/*  pipeline_hash_map_rd.h                                                */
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

#pragma once

#include "core/object/worker_thread_pool.h"
#include "core/os/mutex.h"
#include "core/os/os.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/templates/rb_map.h"
#include "core/templates/rid.h"
#include "core/templates/vector.h"
#include "servers/rendering/rendering_compile_counters.h"
#include "servers/rendering/rendering_device.h"
#include "servers/rendering/rendering_server_enums.h"

#define PRINT_PIPELINE_COMPILATION_KEYS 0

// Background pipeline compilations of every PipelineHashMapRD that haven't finished yet.
inline SafeNumeric<uint32_t> pipeline_hash_map_rd_compilations_in_flight;

template <typename Key, typename CreationClass, typename CreationFunction>
class PipelineHashMapRD {
private:
	void _compile_task(Key p_key) {
		if (!clearing.is_set()) {
			{
				MutexLock local_lock(local_mutex);
				CompilationTimes *times = compilation_times.getptr(p_key.hash());
				if (times != nullptr) {
					times->begun_usec = OS::get_singleton()->get_ticks_usec();
				}
			}
			(creation_object->*creation_function)(p_key);
		}
		pipeline_hash_map_rd_compilations_in_flight.decrement();
		rendering_compiles_finished.increment();
	}

	CreationClass *creation_object = nullptr;
	CreationFunction creation_function = nullptr;
	Mutex *compilations_mutex = nullptr;
	uint32_t *compilations = nullptr;
	RBMap<uint32_t, RID> hash_map;
	LocalVector<Pair<uint32_t, RID>> compiled_queue;
	Mutex compiled_queue_mutex;
	RBMap<uint32_t, Key> compilation_set; // every pipeline asked for, with its key
	struct CompilationTimes {
		uint64_t asked_usec = 0;
		uint64_t begun_usec = 0; // 0: still queued.
	};
	HashMap<uint32_t, CompilationTimes> compilation_times; // and when
	struct CompilationTask {
		WorkerThreadPool::TaskID id = WorkerThreadPool::INVALID_TASK_ID;
		Key key;
	};
	HashMap<uint32_t, CompilationTask> compilation_tasks;
	Mutex local_mutex;
	SafeFlag clearing; // compilations that haven't begun yet are dropped: nothing will draw with them

	bool _add_new_pipelines_to_map() {
		thread_local Vector<uint32_t> hashes_added;
		hashes_added.clear();

		{
			MutexLock lock(compiled_queue_mutex);
			for (const Pair<uint32_t, RID> &pair : compiled_queue) {
				hash_map[pair.first] = pair.second;
				hashes_added.push_back(pair.first);
			}

			compiled_queue.clear();
		}

		{
			MutexLock local_lock(local_mutex);
			for (uint32_t hash : hashes_added) {
				typename HashMap<uint32_t, CompilationTask>::Iterator task_it = compilation_tasks.find(hash);
				if (task_it != compilation_tasks.end()) {
					compilation_tasks.remove(task_it);
				}
			}
		}

		return !hashes_added.is_empty();
	}

	void _wait_for_all_pipelines() {
		thread_local LocalVector<WorkerThreadPool::TaskID> tasks_to_wait;
		tasks_to_wait.clear();
		{
			MutexLock local_lock(local_mutex);
			for (const KeyValue<uint32_t, CompilationTask> &key_value : compilation_tasks) {
				tasks_to_wait.push_back(key_value.value.id);
			}
		}

		for (WorkerThreadPool::TaskID task_id : tasks_to_wait) {
			WorkerThreadPool::get_singleton()->wait_for_task_completion(task_id);
		}
	}

public:
	void add_compiled_pipeline(uint32_t p_hash, RID p_pipeline) {
		compiled_queue_mutex.lock();
		compiled_queue.push_back({ p_hash, p_pipeline });
		compiled_queue_mutex.unlock();
	}

	// Start compilation of a pipeline ahead of time in the background. Returns true if the compilation was started, false if it wasn't required. Source is only used for collecting statistics.
	void compile_pipeline(const Key &p_key, uint32_t p_key_hash, RSE::PipelineSource p_source, bool p_high_priority) {
		DEV_ASSERT((creation_object != nullptr) && (creation_function != nullptr) && "Creation object and function was not set before attempting to compile a pipeline.");

		MutexLock local_lock(local_mutex);
		if (compilation_set.has(p_key_hash)) {
			// Check if the pipeline was already submitted.
			return;
		}

		// Record the pipeline as submitted, a task can't be started for it again.
		compilation_set.insert(p_key_hash, p_key);
		compilation_times.insert(p_key_hash, { OS::get_singleton()->get_ticks_usec(), 0 });

		if (compilations_mutex != nullptr) {
			MutexLock compilations_lock(*compilations_mutex);
			compilations[p_source]++;
		}

#if PRINT_PIPELINE_COMPILATION_KEYS
		String source_name = "UNKNOWN";
		switch (p_source) {
			case RSE::PIPELINE_SOURCE_CANVAS:
				source_name = "CANVAS";
				break;
			case RSE::PIPELINE_SOURCE_MESH:
				source_name = "MESH";
				break;
			case RSE::PIPELINE_SOURCE_SURFACE:
				source_name = "SURFACE";
				break;
			case RSE::PIPELINE_SOURCE_DRAW:
				source_name = "DRAW";
				break;
			case RSE::PIPELINE_SOURCE_SPECIALIZATION:
				source_name = "SPECIALIZATION";
				break;
		}

		print_line("HASH:", p_key_hash, "SOURCE:", source_name);
#endif

		// Queue a background compilation task.
		pipeline_hash_map_rd_compilations_in_flight.increment();
		WorkerThreadPool::TaskID task_id = WorkerThreadPool::get_singleton()->add_template_task(this, &PipelineHashMapRD::_compile_task, p_key, p_high_priority, "PipelineCompilation");
		compilation_tasks.insert(p_key_hash, { task_id, p_key });
	}

	// Whether a compilation of this pipeline was ever started (precompiled or requested by an earlier draw). A draw that
	// waits for a pipeline nothing submitted is a precompilation miss (PIPELINE_STALL_LOG).
	bool was_compilation_submitted(uint32_t p_key_hash) {
		MutexLock local_lock(local_mutex);
		return compilation_set.has(p_key_hash);
	}

	// When that was, and when the compilation itself began (0: not yet), in microseconds since the engine's start.
	void get_compilation_times(uint32_t p_key_hash, uint64_t &r_asked_usec, uint64_t &r_begun_usec) {
		MutexLock local_lock(local_mutex);
		const CompilationTimes *times = compilation_times.getptr(p_key_hash);
		r_asked_usec = times ? times->asked_usec : 0;
		r_begun_usec = times ? times->begun_usec : 0;
	}

	void wait_for_pipeline(uint32_t p_key_hash) {
		WorkerThreadPool::TaskID task_id_to_wait = WorkerThreadPool::INVALID_TASK_ID;

		{
			MutexLock local_lock(local_mutex);
			if (!compilation_set.has(p_key_hash)) {
				// The pipeline was never submitted, we can't wait for it.
				return;
			}

			typename HashMap<uint32_t, CompilationTask>::Iterator task_it = compilation_tasks.find(p_key_hash);
			if (task_it != compilation_tasks.end()) {
				// Wait for and remove the compilation task if it exists.
				task_id_to_wait = task_it->value.id;
				compilation_tasks.remove(task_it);
			}
		}

		if (task_id_to_wait != WorkerThreadPool::INVALID_TASK_ID) {
			WorkerThreadPool::get_singleton()->wait_for_task_completion(task_id_to_wait);
		}
	}

	// Whether get_pipeline() would return without waiting: the pipeline is compiled (or failed to). If not, its
	// compilation is queued at high priority (nothing happens if it already is) and this never waits.
	bool is_pipeline_ready(const Key &p_key, uint32_t p_key_hash, RSE::PipelineSource p_source) {
		if (hash_map.has(p_key_hash)) {
			return true;
		}
		if (_add_new_pipelines_to_map() && hash_map.has(p_key_hash)) {
			return true;
		}
		compile_pipeline(p_key, p_key_hash, p_source, true);
		return false;
	}

	// Whether a draw with this pipeline waits for nothing: it is compiled, or failed to. False too if nobody asked for it.
	bool is_pipeline_settled(uint32_t p_key_hash) {
		if (hash_map.has(p_key_hash) || (_add_new_pipelines_to_map() && hash_map.has(p_key_hash))) {
			return true;
		}
		MutexLock local_lock(local_mutex);
		if (!compilation_set.has(p_key_hash)) {
			return false;
		}
		const CompilationTask *task = compilation_tasks.getptr(p_key_hash);
		return task == nullptr || WorkerThreadPool::get_singleton()->is_task_completed(task->id);
	}

	// The keys of every pipeline asked for so far, compiled or not.
	void get_submitted_keys(LocalVector<Key> &r_keys) {
		MutexLock local_lock(local_mutex);
		r_keys.clear();
		for (const KeyValue<uint32_t, Key> &E : compilation_set) {
			r_keys.push_back(E.value);
		}
	}

	// Whether a compilation still runs or waits for a worker. Unlike has_compilations_pending(), a failed one is over.
	bool is_compiling() {
		MutexLock local_lock(local_mutex);
		for (const KeyValue<uint32_t, CompilationTask> &E : compilation_tasks) {
			if (!WorkerThreadPool::get_singleton()->is_task_completed(E.value.id)) {
				return true;
			}
		}
		return false;
	}

	// Whether any pipeline of this map is still compiling.
	bool has_compilations_pending() {
		_add_new_pipelines_to_map();
		MutexLock local_lock(local_mutex);
		return !compilation_tasks.is_empty();
	}

	// The same for the pipelines p_which(key) names.
	template <typename Which>
	bool has_compilations_pending(Which p_which) {
		_add_new_pipelines_to_map();
		MutexLock local_lock(local_mutex);
		for (const KeyValue<uint32_t, CompilationTask> &task : compilation_tasks) {
			if (p_which(task.value.key)) {
				return true;
			}
		}
		return false;
	}

	// Retrieve a pipeline. It'll return an empty pipeline if it's not available yet, but it'll be guaranteed to succeed if 'wait for compilation' is true and stall as necessary. Source is just an optional number to aid debugging.
	RID get_pipeline(const Key &p_key, uint32_t p_key_hash, bool p_wait_for_compilation, RSE::PipelineSource p_source) {
		RBMap<uint32_t, RID>::Element *e = hash_map.find(p_key_hash);

		if (e == nullptr) {
			// Check if there's any new pipelines that need to be added and try again. This method triggers a mutex lock.
			if (_add_new_pipelines_to_map()) {
				e = hash_map.find(p_key_hash);
			}
		}

		if (e == nullptr) {
			// Request compilation. The method will ignore the request if it's already being compiled.
			compile_pipeline(p_key, p_key_hash, p_source, p_wait_for_compilation);

			if (p_wait_for_compilation) {
				wait_for_pipeline(p_key_hash);
				_add_new_pipelines_to_map();

				e = hash_map.find(p_key_hash);
				if (e != nullptr) {
					return e->value();
				} else {
					// Pipeline could not be compiled due to an internal error. Store an empty RID so compilation is not attempted again.
					hash_map[p_key_hash] = RID();
					return RID();
				}
			} else {
				return RID();
			}
		} else {
			return e->value();
		}
	}

	// Delete all cached pipelines. Waits for the compilations that have begun; those still queued are dropped.
	void clear_pipelines() {
		clearing.set();
		_wait_for_all_pipelines();
		clearing.clear();
		_add_new_pipelines_to_map();

		for (KeyValue<uint32_t, RID> entry : hash_map) {
			if (entry.value.is_valid()) { // Null: it could not be compiled.
				RD::get_singleton()->free_rid(entry.value);
			}
		}

		hash_map.clear();
		compilation_set.clear();
		compilation_times.clear();
		MutexLock local_lock(local_mutex);
		compilation_tasks.clear(); // the dropped ones: their tasks are over
	}

	// Set the external pipeline compilations array to increase the counters on every time a pipeline is compiled.
	void set_compilations(uint32_t *p_compilations, Mutex *p_compilations_mutex) {
		compilations = p_compilations;
		compilations_mutex = p_compilations_mutex;
	}

	void set_creation_object_and_function(CreationClass *p_creation_object, CreationFunction p_creation_function) {
		creation_object = p_creation_object;
		creation_function = p_creation_function;
	}

	PipelineHashMapRD() {}

	~PipelineHashMapRD() {
		clear_pipelines();
	}
};
