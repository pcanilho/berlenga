/**************************************************************************/
/*  command_queue_mt.h                                                    */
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
#include "core/os/frame_cpu_stats.h"
#include "core/os/mutex.h"
#include "core/os/os.h"
#include "core/os/slow_call_trace.h"
#include "core/templates/local_vector.h"
#include "core/templates/simple_type.h"
#include "core/templates/tuple.h"
#include "core/typedefs.h"

class CommandQueueMT {
	static const size_t MAX_COMMAND_SIZE = 1024;

	struct CommandBase {
		bool sync = false;
		const char *name = nullptr; // The server call that queued it, while SlowCallTrace is on.
		virtual void call() = 0;
		virtual ~CommandBase() = default;

		CommandBase(bool p_sync) :
				sync(p_sync) {}
	};

	template <typename T, typename M, bool NeedsSync, typename... Args>
	struct Command : public CommandBase {
		T *instance;
		M method;
		Tuple<GetSimpleTypeT<Args>...> args;

		template <typename... FwdArgs>
		_FORCE_INLINE_ Command(T *p_instance, M p_method, FwdArgs &&...p_args) :
				CommandBase(NeedsSync), instance(p_instance), method(p_method), args(std::forward<FwdArgs>(p_args)...) {}

		void call() override {
			call_impl(BuildIndexSequence<sizeof...(Args)>{});
		}

	private:
		template <size_t... I>
		_FORCE_INLINE_ void call_impl(IndexSequence<I...>) {
			// Move out of the Tuple, this will be destroyed as soon as the call is complete.
			(instance->*method)(std::move(get<I>())...);
		}

		// This method exists so we can call it in the parameter pack expansion in call_impl.
		template <size_t I>
		_FORCE_INLINE_ auto &get() { return ::tuple_get<I>(args); }
	};

	// Separate class from Command so we can save the space of the ret pointer for commands that don't return.
	template <typename T, typename M, typename R, typename... Args>
	struct CommandRet : public CommandBase {
		T *instance;
		M method;
		R *ret;
		Tuple<GetSimpleTypeT<Args>...> args;

		_FORCE_INLINE_ CommandRet(T *p_instance, M p_method, R *p_ret, GetSimpleTypeT<Args>... p_args) :
				CommandBase(true), instance(p_instance), method(p_method), ret(p_ret), args{ p_args... } {}

		void call() override {
			*ret = call_impl(BuildIndexSequence<sizeof...(Args)>{});
		}

	private:
		template <size_t... I>
		_FORCE_INLINE_ R call_impl(IndexSequence<I...>) {
			// Move out of the Tuple, this will be destroyed as soon as the call is complete.
			return (instance->*method)(std::move(get<I>())...);
		}

		// This method exists so we can call it in the parameter pack expansion in call_impl.
		template <size_t I>
		_FORCE_INLINE_ auto &get() { return ::tuple_get<I>(args); }
	};

	/***** BASE *******/

	static const uint32_t DEFAULT_COMMAND_MEM_SIZE_KB = 192;
	// Lazy commands (push_lazy()) wake the pump once this much is waiting: some 1,200 moved instances.
	static const uint32_t LAZY_WAKE_SIZE = 128 * 1024;

	inline static thread_local bool flushing = false;

	BinaryMutex mutex;
	LocalVector<uint8_t> command_mem; // What is pushed. Guarded by the mutex.
	// What a flush is running: it takes everything pushed so far at once and runs it without the mutex, so a frame's
	// thousands of small commands cost it and the pushing threads one lock instead of two each.
	LocalVector<uint8_t> running_mem;
	bool running = false; // A thread is in a flush. Guarded by the mutex.
	ConditionVariable sync_cond_var;
	uint32_t sync_head = 0;
	uint32_t sync_tail = 0;
	uint32_t sync_awaiters = 0;
	WorkerThreadPool::TaskID pump_task_id = WorkerThreadPool::INVALID_TASK_ID;
	// The pump has been woken since the queue was last emptied: it flushes until the queue is empty, so commands pushed
	// meanwhile are run by that same flush and need no wake of their own. Waking it for every command made the render
	// thread run one command per wake-up, and cost the pushing thread a futex syscall each (a skeleton's per-bone
	// updates were hundreds a frame). Guarded by the mutex.
	bool pump_notified = false;
	bool frame_cpu_stats = false;
	std::atomic<bool> pending{ false };

	template <typename T, typename... Args>
	_FORCE_INLINE_ void create_command(Args &&...p_args) {
		// alloc size is size+T+safeguard
		constexpr uint64_t alloc_size = ((sizeof(T) + 8U - 1U) & ~(8U - 1U));
		static_assert(alloc_size < UINT32_MAX, "Type too large to fit in the command queue.");

		uint64_t size = command_mem.size();
		command_mem.resize(size + alloc_size + sizeof(uint64_t));
		*(uint64_t *)&command_mem[size] = alloc_size;
		void *cmd = &command_mem[size + sizeof(uint64_t)];
		T *command = memnew_placement(cmd, T(std::forward<Args>(p_args)...));
		command->name = SlowCallTrace::current;
		pending.store(true);
	}

	template <typename T, bool NeedsSync, bool Lazy = false, typename... Args>
	_FORCE_INLINE_ void _push_internal(MutexLock<BinaryMutex> &p_lock, Args &&...args) {
		create_command<T>(std::forward<Args>(args)...);

		if constexpr (Lazy) {
			if (command_mem.size() < LAZY_WAKE_SIZE) {
				return;
			}
		}

		if (pump_task_id != WorkerThreadPool::INVALID_TASK_ID && !pump_notified) {
			pump_notified = true;
			WorkerThreadPool::get_singleton()->notify_yield_over(pump_task_id);
		}

		if constexpr (NeedsSync) {
			sync_tail++;
			_wait_for_sync(p_lock);
		}
	}

	_FORCE_INLINE_ void _sync_internal(MutexLock<BinaryMutex> &p_lock) {
		using MethodType = decltype(&CommandQueueMT::_no_op);
		using CommandType = Command<CommandQueueMT, MethodType, true>;
		static_assert(sizeof(CommandType) <= MAX_COMMAND_SIZE);
		_push_internal<CommandType, true>(p_lock, this, &CommandQueueMT::_no_op);
	}

	_FORCE_INLINE_ void _prevent_sync_wraparound() {
		bool safe_to_reset = !sync_awaiters;
		bool already_sync_to_latest = sync_head == sync_tail;
		if (safe_to_reset && already_sync_to_latest) {
			sync_head = 0;
			sync_tail = 0;
		}
	}

	// While it runs, the waits in it count as its own, not as those of the call that happened to flush the queue.
	static void _call_traced(CommandBase *p_command) {
		const char *payer = SlowCallTrace::current;
		SlowCallTrace::current = p_command->name;
		const uint64_t begin = OS::get_singleton()->get_ticks_usec();
		p_command->call();
		SlowCallTrace::note_queued_call(p_command->name, payer, OS::get_singleton()->get_ticks_usec() - begin);
		SlowCallTrace::current = payer;
	}

	void _flush() {
		// Safeguard against trying to re-lock the binary mutex.
		if (flushing) {
			return;
		}

		flushing = true;

		MutexLock lock(mutex);

		if (unlikely(running)) {
			// Another thread is flushing.
			_sync_internal(lock);
			flushing = false;
			return;
		}
		running = true;

		const uint64_t begin_usec = unlikely(frame_cpu_stats && FrameCpuStats::enabled()) ? OS::get_singleton()->get_ticks_usec() : 0;
		while (!command_mem.is_empty()) {
			SWAP(command_mem, running_mem);
			lock.temp_unlock();

			// Nothing is added to running_mem, so the commands run where they are.
			uint64_t read_ptr = 0;
			while (read_ptr < running_mem.size()) {
				const uint64_t size = *(uint64_t *)&running_mem[read_ptr];
				read_ptr += sizeof(uint64_t);
				CommandBase *cmd = reinterpret_cast<CommandBase *>(&running_mem[read_ptr]);
				if (unlikely(SlowCallTrace::enabled)) {
					_call_traced(cmd);
				} else {
					cmd->call();
				}
				if (unlikely(cmd->sync)) {
					lock.temp_relock();
					sync_head++;
					lock.temp_unlock(); // Give an opportunity to awaiters right away.
					sync_cond_var.notify_all();
				}
				cmd->~CommandBase();
				read_ptr += size;
			}
			running_mem.clear();

			lock.temp_relock();
		}

		running = false;
		pending.store(false);
		pump_notified = false; // Empty again: the next command wakes the pump.

		_prevent_sync_wraparound();

		if (unlikely(begin_usec != 0)) {
			FrameCpuStats::queue_run(OS::get_singleton()->get_ticks_usec() - begin_usec);
		}

		flushing = false;
	}

	_FORCE_INLINE_ void _wait_for_sync(MutexLock<BinaryMutex> &p_lock) {
		sync_awaiters++;
		uint32_t sync_head_goal = sync_tail;
		do {
			sync_cond_var.wait(p_lock);
		} while (sync_head < sync_head_goal);
		sync_awaiters--;
		_prevent_sync_wraparound();
	}

	void _no_op() {}

public:
	template <typename T, typename M, typename... Args>
	void push(T *p_instance, M p_method, Args &&...p_args) {
		MutexLock lock(mutex);
		// Standard command, no sync.
		using CommandType = Command<T, M, false, Args...>;
		static_assert(sizeof(CommandType) <= MAX_COMMAND_SIZE);
		_push_internal<CommandType, false>(lock, p_instance, p_method, std::forward<Args>(p_args)...);
	}

	// For small commands that come by the thousand a frame and whose effect nobody waits for (an instance's transform).
	// The pump isn't woken for each: they run, in order, with the next ordinary command or sync, or once there are many.
	template <typename T, typename M, typename... Args>
	void push_lazy(T *p_instance, M p_method, Args &&...p_args) {
		MutexLock lock(mutex);
		using CommandType = Command<T, M, false, Args...>;
		static_assert(sizeof(CommandType) <= MAX_COMMAND_SIZE);
		_push_internal<CommandType, false, true>(lock, p_instance, p_method, std::forward<Args>(p_args)...);
	}

	template <typename T, typename M, typename... Args>
	void push_and_sync(T *p_instance, M p_method, Args... p_args) {
		MutexLock lock(mutex);
		// Standard command, sync.
		using CommandType = Command<T, M, true, Args...>;
		static_assert(sizeof(CommandType) <= MAX_COMMAND_SIZE);
		_push_internal<CommandType, true>(lock, p_instance, p_method, std::forward<Args>(p_args)...);
	}

	template <typename T, typename M, typename R, typename... Args>
	void push_and_ret(T *p_instance, M p_method, R *r_ret, Args... p_args) {
		MutexLock lock(mutex);
		// Command with return value, sync.
		using CommandType = CommandRet<T, M, R, Args...>;
		static_assert(sizeof(CommandType) <= MAX_COMMAND_SIZE);
		_push_internal<CommandType, true>(lock, p_instance, p_method, r_ret, std::forward<Args>(p_args)...);
	}

	_FORCE_INLINE_ void flush_if_pending() {
		if (unlikely(pending.load())) {
			_flush();
		}
	}

	void flush_all() {
		_flush();
	}

	void sync() {
		MutexLock lock(mutex);
		_sync_internal(lock);
	}

	void wait_and_flush() {
		ERR_FAIL_COND(pump_task_id == WorkerThreadPool::INVALID_TASK_ID);
		WorkerThreadPool::get_singleton()->wait_for_task_completion(pump_task_id);
		_flush();
	}

	// The time its commands take counts as the render thread's queued calls (BERLENGA_FRAME_CPU_STATS).
	void set_frame_cpu_stats(bool p_enable) { frame_cpu_stats = p_enable; }

	void set_pump_task_id(WorkerThreadPool::TaskID p_task_id) {
		MutexLock lock(mutex);
		pump_task_id = p_task_id;
	}

	CommandQueueMT() {
		command_mem.reserve(DEFAULT_COMMAND_MEM_SIZE_KB * 1024);
	}
};
