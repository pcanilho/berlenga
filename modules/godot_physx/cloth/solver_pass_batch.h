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
// frame is drawn. Each solver is a chain of small passes with a barrier after each; run one solver at a
// time, the GPU mostly waits at those barriers with a few microseconds of work between them. The
// solvers share no data, so the first pass of every solver runs side by side, then one barrier, then
// the second passes, and so on: as many barriers as the longest chain has. (Unreal's Niagara runs the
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
		uint8_t push_constant[32] = {};
	};

	struct Chain {
		RID pipeline;
		RID uniform_set;
		uint32_t push_constant_size = 0;
		LocalVector<Pass> passes;
		// Read back once the chain has run (set in the solver's step, it would read the frame before).
		RID read_buffer;
		uint32_t read_size = 0;
		Callable on_read;

		template <typename T>
		void add(const T &p_push_constant, uint32_t p_groups) {
			static_assert(sizeof(T) <= sizeof(Pass::push_constant));
			Pass pass;
			pass.groups = p_groups;
			memcpy(pass.push_constant, &p_push_constant, sizeof(T));
			push_constant_size = sizeof(T);
			passes.push_back(pass);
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
