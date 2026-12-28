/**************************************************************************/
/*  compute_kit_rd.h                                                      */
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
#include "core/os/condition_variable.h"
#include "core/os/mutex.h"
#include "core/templates/local_vector.h"
#include "servers/rendering/renderer_rd/shader_rd.h"

#include <atomic>

// The compute pipelines of one feature (a solver's passes) on the main RenderingDevice: compiled once a process, on
// worker threads, from GLSL_HEADER sources (the text of a .glsl file with one #[compute] stage). Each pass goes through
// ShaderRD, so it is read back from the shader cache on the next launch and baked by an export with the shader baker.
//
// A kit is a static object. start() may be called from any thread, as early as the need is known
// (SceneState::add_type_callback(): when a scene that holds the node is loaded). Users either wait() or ask to be called with when_ready().
class ComputeKitRD {
public:
	struct Source {
		const char *name;
		const char *code;
		const char *params = nullptr; // put in place of @PARAMS@
	};

	// What the kits have done since the start, for the logs.
	struct Counts {
		uint32_t compiled = 0; // passes made
		uint32_t pending = 0; // passes on their way
		uint32_t on_workers = 0; // of those, on a worker thread
		uint32_t reused = 0; // passes asked for that were made, or on their way, already
		uint32_t waits = 0; // times a thread had to stand still for a pass
		uint64_t wait_usec = 0;
	};

private:
	static void _rt_free_passes(uint64_t p_kit);
	void _free_passes();

	class PassShader : public ShaderRD {
		CharString source; // ShaderRD keeps a pointer to it

	public:
		PassShader(const Source &p_source);
	};

	enum State : uint32_t {
		STATE_IDLE,
		STATE_COMPILING,
		STATE_READY,
		STATE_FAILED,
	};

	struct Pass {
		ComputeKitRD *kit = nullptr;
		uint32_t index = 0;
		std::atomic<uint32_t> state{ STATE_IDLE };
		PassShader *shader_rd = nullptr;
		RID version;
		RID shader;
		RID pipeline;
		WorkerThreadPool::TaskID task = WorkerThreadPool::INVALID_TASK_ID;
	};

	struct Waiting {
		uint64_t passes = 0;
		Callable callable;
	};

	const char *name = nullptr;
	const Source *sources = nullptr;
	uint32_t count = 0;
	Pass *passes = nullptr;

	Mutex mutex; // passes' tasks and shaders, and waiting
	BinaryMutex done_mutex;
	ConditionVariable done_cond;
	LocalVector<Waiting> waiting;

	static LocalVector<ComputeKitRD *> &_kits();
	static inline Mutex counts_mutex;
	static Counts counts;

	void _make_shader(Pass &p_pass);
	void _compile(Pass &p_pass);
	static void _compile_task(void *p_pass);

public:
	static constexpr uint64_t ALL = ~uint64_t(0);

	void start(uint64_t p_passes = ALL);
	// All compiled, or failed.
	bool is_ready(uint64_t p_passes = ALL) const;
	// False if one of them failed.
	bool wait(uint64_t p_passes = ALL);
	// Calls p_callable once is_ready(p_passes): at once, or on the thread that finishes the last of them.
	void when_ready(uint64_t p_passes, const Callable &p_callable);

	RID get_shader(uint32_t p_pass) const;
	RID get_pipeline(uint32_t p_pass) const;

	// Before the RenderingDevice goes. The kit can be started again.
	void free_passes();

	// Every kit's shaders, not compiled, so that an export bakes them and the offline variant check sees them.
	static void make_all_shaders();
	static Counts get_counts();

	template <uint32_t N>
	ComputeKitRD(const char *p_name, const Source (&p_sources)[N]) :
			ComputeKitRD(p_name, p_sources, N) {}
	ComputeKitRD(const char *p_name, const Source *p_sources, uint32_t p_count);
	~ComputeKitRD();
};
