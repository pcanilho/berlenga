/**************************************************************************/
/*  solver_pass_batch.h                                                   */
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

#include "core/templates/local_vector.h"
#include "core/templates/rid.h"
#include "core/variant/callable.h"

class RenderingDevice;

// The compute passes of every cloth and hair solver stepped this frame, run together just before the
// frame is drawn. A solver is many small passes that wait on each other; run one at a time, the GPU
// mostly waits at the barriers with a few microseconds of work between them. So a solver gives each
// pass a stage, one past the last pass it needs, and all the passes of a stage run side by side (the
// dependency levels of a frame graph), those of the other solvers too, which share no data with it:
// as many barriers as the longest line of passes that need each other. (Unreal's Niagara runs the
// simulation stages of its emitters the same way.) The results are the same, bit for bit.
//
// All but connect() on the render thread.
class SolverPassBatch {
public:
	enum Kind {
		KIND_CLOTH, // first: hair collides with this frame's cloth
		KIND_HAIR,
		KIND_MAX,
	};

	struct Pass {
		uint32_t groups = 0;
		uint32_t stage = 0;
		uint8_t push_constant[32] = {};
	};

	struct Chain {
		RID pipeline;
		RID uniform_set;
		uint32_t push_constant_size = 0;
		LocalVector<Pass> passes;
		uint32_t stages = 0;
		// Read back once the chain has run (set in the solver's step, it would read the frame before).
		RID read_buffer;
		uint32_t read_size = 0;
		Callable on_read;

		// After every pass added so far.
		template <typename T>
		void add(const T &p_push_constant, uint32_t p_groups) {
			add_at(p_push_constant, p_groups, stages);
		}

		// Beside the other passes of p_stage, whose data it must not touch, in any order of adding.
		// Returns the stage after it.
		template <typename T>
		uint32_t add_at(const T &p_push_constant, uint32_t p_groups, uint32_t p_stage) {
			static_assert(sizeof(T) <= sizeof(Pass::push_constant));
			Pass pass;
			pass.groups = p_groups;
			pass.stage = p_stage;
			memcpy(pass.push_constant, &p_push_constant, sizeof(T));
			push_constant_size = sizeof(T);
			passes.push_back(pass);
			stages = MAX(stages, p_stage + 1);
			return p_stage + 1;
		}
	};

	// Runs the frame's chains when RenderingServer is about to draw. Main thread, before each step.
	static void connect();
	// p_owner: the solver, which has one chain waiting at most (flush_owner() before the next). A local
	// device runs it at once.
	static void add(RenderingDevice *p_rd, bool p_local, const void *p_owner, Kind p_kind, Chain &&p_chain);
	static void flush_owner(const void *p_owner);
	// Before a solver frees or changes what a waiting chain may use.
	static void flush();
};
