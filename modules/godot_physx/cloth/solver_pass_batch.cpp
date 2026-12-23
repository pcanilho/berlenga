/**************************************************************************/
/*  solver_pass_batch.cpp                                                 */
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

#include "solver_pass_batch.h"

#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "servers/rendering/rendering_device.h"
#include "servers/rendering/rendering_server.h"
#include "servers/rendering/rendering_server_globals.h"

namespace {

struct Waiting {
	const void *owner = nullptr;
	SolverPassBatch::Chain chain;
};

LocalVector<Waiting> waiting[SolverPassBatch::KIND_MAX];
RenderingDevice *waiting_rd = nullptr;

void run_chains(RenderingDevice *p_rd, const SolverPassBatch::Chain *const *p_chains, uint32_t p_count) {
	uint32_t longest = 0;
	for (uint32_t i = 0; i < p_count; i++) {
		longest = MAX(longest, p_chains[i]->passes.size());
	}
	if (longest == 0) {
		return;
	}
	RD::ComputeListID cl = p_rd->compute_list_begin();
	RID pipeline;
	RID uniform_set;
	for (uint32_t k = 0; k < longest; k++) {
		for (uint32_t i = 0; i < p_count; i++) {
			const SolverPassBatch::Chain &chain = *p_chains[i];
			if (k >= chain.passes.size()) {
				continue;
			}
			if (chain.pipeline != pipeline) {
				pipeline = chain.pipeline;
				uniform_set = RID();
				p_rd->compute_list_bind_compute_pipeline(cl, pipeline);
			}
			if (chain.uniform_set != uniform_set) {
				uniform_set = chain.uniform_set;
				p_rd->compute_list_bind_uniform_set(cl, uniform_set, 0);
			}
			const SolverPassBatch::Pass &pass = chain.passes[k];
			p_rd->compute_list_set_push_constant(cl, pass.push_constant, chain.push_constant_size);
			p_rd->compute_list_dispatch(cl, pass.groups, 1, 1);
		}
		p_rd->compute_list_add_barrier(cl);
	}
	p_rd->compute_list_end();
	for (uint32_t i = 0; i < p_count; i++) {
		if (p_chains[i]->read_buffer.is_valid()) {
			p_rd->buffer_get_data_async(p_chains[i]->read_buffer, p_chains[i]->on_read, 0, p_chains[i]->read_size);
		}
	}
}

void before_draw() {
	RenderingServer::get_singleton()->call_on_render_thread(callable_mp_static(&SolverPassBatch::flush));
}

} // namespace

void SolverPassBatch::connect() {
	static bool connected = false;
	if (!connected) {
		connected = true;
		RenderingServer::get_singleton()->connect(SNAME("frame_pre_draw"), callable_mp_static(&before_draw));
	}
}

void SolverPassBatch::add(RenderingDevice *p_rd, bool p_local, const void *p_owner, Kind p_kind, Chain &&p_chain) {
	if (p_local) {
		const Chain *chain = &p_chain;
		run_chains(p_rd, &chain, 1);
		p_rd->submit();
		p_rd->sync();
		return;
	}
	waiting_rd = p_rd;
	Waiting w;
	w.owner = p_owner;
	w.chain = std::move(p_chain);
	waiting[p_kind].push_back(std::move(w));
	// For timing the two against each other.
	static const bool one_by_one = OS::get_singleton()->get_environment("BERLENGA_SOLVERS_ONE_BY_ONE") == "1";
	if (one_by_one) {
		flush();
	}
}

void SolverPassBatch::flush_owner(const void *p_owner) {
	for (const LocalVector<Waiting> &kind : waiting) {
		for (const Waiting &w : kind) {
			if (w.owner == p_owner) {
				flush();
				return;
			}
		}
	}
}

void SolverPassBatch::flush() {
	static const char *const begin[KIND_MAX] = { "Cloth solve", "Hair solve" };
	static const char *const end[KIND_MAX] = { "< Cloth solve", "< Hair solve" };
	for (int kind = 0; kind < KIND_MAX; kind++) {
		LocalVector<const Chain *> chains;
		for (const Waiting &w : waiting[kind]) {
			// A cloth freed since took the uniform sets of the hair on it along: that hair skips a frame.
			if (waiting_rd->uniform_set_is_valid(w.chain.uniform_set)) {
				chains.push_back(&w.chain);
			}
		}
		if (!chains.is_empty()) {
			RENDER_TIMESTAMP(begin[kind]);
			run_chains(waiting_rd, chains.ptr(), chains.size());
			RENDER_TIMESTAMP(end[kind]);
		}
		waiting[kind].clear();
	}
}
