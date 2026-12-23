/**************************************************************************/
/*  live_water_gpu.cpp                                                    */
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

#include "live_water_gpu.h"
#include "live_water.glsl.gen.h"

#include "core/object/callable_mp.h"
#include "servers/rendering/rendering_device.h"
#include "servers/rendering/rendering_device_binds.h"
#include "servers/rendering/rendering_server.h"
#include "servers/rendering/rendering_server_globals.h"

namespace {
// As live_water.glsl's Push (std430, 48 bytes).
struct Push {
	int32_t pass_id;
	int32_t nx;
	int32_t nz;
	int32_t flags;
	float dt;
	float cell;
	float accel;
	float keep;
	float rain;
	float foam_speed;
	float pad0;
	float pad1;
};
static_assert(sizeof(Push) == 48, "push constant layout");

enum {
	FLAG_OPEN_EDGES = 1,
	FLAG_FIRST = 2,
	FLAG_RAIN = 4,
	FLAG_BODIES = 8,
	FLAG_ADDED = 16,
};

void _rt_free_rids(const Array &p_rids) {
	RenderingDevice *rd = RenderingServer::get_singleton() ? RenderingServer::get_singleton()->get_rendering_device() : nullptr;
	if (!rd) {
		return;
	}
	for (int i = 0; i < p_rids.size(); i++) {
		const RID r = p_rids[i];
		if (r.is_valid()) {
			rd->free_rid(r);
		}
	}
}
} // namespace

bool LiveWaterGPU::is_available() {
	RenderingServer *rs = RenderingServer::get_singleton();
	return rs && rs->get_rendering_device() != nullptr;
}

LiveWaterGPU::LiveWaterGPU() {
	RenderingServer *rs = RenderingServer::get_singleton();
	rd = rs ? rs->get_rendering_device() : nullptr;
}

LiveWaterGPU::~LiveWaterGPU() {
	// Dropped without shutdown(): free on the render thread, uniform set and buffers before the shader.
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs || !rd || (!shader.is_valid() && !buf_state.is_valid())) {
		return;
	}
	Array rids;
	rids.push_back(uset);
	rids.push_back(buf_ground);
	rids.push_back(buf_state);
	rids.push_back(buf_flux);
	rids.push_back(buf_occupied);
	rids.push_back(buf_inflow);
	rids.push_back(buf_added);
	rids.push_back(shader);
	rs->call_on_render_thread(callable_mp_static(&_rt_free_rids).bind(rids));
}

void LiveWaterGPU::shutdown() {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs || !rd) {
		return;
	}
	rs->call_on_render_thread(callable_mp(this, &LiveWaterGPU::rt_free));
	rs->sync();
}

bool LiveWaterGPU::take(PackedFloat32Array &r_state, uint64_t &r_ticket, double &r_lost) {
	MutexLock lock(mutex);
	if (!ready) {
		return false;
	}
	r_state = result;
	r_ticket = result_ticket;
	r_lost = lost_since_take;
	lost_since_take = 0.0;
	ready = false;
	return true;
}

void LiveWaterGPU::run(int p_nx, int p_nz, const PackedFloat32Array &p_params, const PackedFloat32Array &p_ground, const PackedFloat32Array &p_state, bool p_zero_flux, const PackedFloat32Array &p_occupied, const PackedFloat32Array &p_inflow, const PackedFloat32Array &p_added, uint64_t p_ticket, bool p_sync) {
	RenderingServer *rs = RenderingServer::get_singleton();
	ERR_FAIL_COND(p_nx < 2 || p_nz < 2 || p_params.size() != P_COUNT);
	if (!rs || !rd || failed) {
		return;
	}
	rs->call_on_render_thread(callable_mp(this, &LiveWaterGPU::rt_run).bind(p_nx, p_nz, p_params, p_ground, p_state, p_zero_flux, p_occupied, p_inflow, p_added, p_ticket, p_sync));
	if (p_sync) {
		rs->sync();
	}
}

// ---------------------------------------------------------------------------------------------------------
// Render thread

void LiveWaterGPU::_rt_compile() {
	if (compiled || failed) {
		return;
	}
	Ref<RDShaderFile> sf;
	sf.instantiate();
	if (sf->parse_versions_from_text(live_water_shader_glsl) != OK) {
		ERR_PRINT("PhysXLiveWater3D: the GPU solver's shader failed to compile; staying on the CPU.");
		failed = true;
		return;
	}
	shader = rd->shader_create_from_spirv(sf->get_spirv_stages(), "LiveWater pipes");
	if (shader.is_null()) {
		ERR_PRINT("PhysXLiveWater3D: the GPU solver's shader failed to build; staying on the CPU.");
		failed = true;
		return;
	}
	pipeline = rd->compute_pipeline_create(shader);
	compiled = pipeline.is_valid();
	failed = !compiled;
}

void LiveWaterGPU::_rt_free_buffers() {
	RID *bufs[] = { &uset, &buf_ground, &buf_state, &buf_flux, &buf_occupied, &buf_inflow, &buf_added };
	for (RID *b : bufs) {
		if (b->is_valid()) {
			rd->free_rid(*b);
		}
		*b = RID();
	}
}

void LiveWaterGPU::_rt_ensure(int p_nx, int p_nz) {
	if (p_nx == nx && p_nz == nz && buf_state.is_valid()) {
		return;
	}
	_rt_free_buffers();
	nx = p_nx;
	nz = p_nz;
	const int n = nx * nz;
	// Created zeroed: a new area is dry, at rest, with no inflow.
	auto make = [&](int p_floats, const char *p_name) {
		Vector<uint8_t> zeros;
		zeros.resize(p_floats * 4);
		zeros.fill(0);
		const RID b = rd->storage_buffer_create(p_floats * 4, zeros.span());
		rd->set_resource_name(b, p_name);
		return b;
	};
	buf_ground = make(n, "LiveWater ground");
	buf_state = make(5 * n, "LiveWater state");
	buf_flux = make(4 * n, "LiveWater flux");
	buf_occupied = make(n, "LiveWater occupied");
	buf_inflow = make(n, "LiveWater inflow");
	buf_added = make(n, "LiveWater added");
	Vector<RD::Uniform> uniforms;
	auto add = [&](int p_binding, RID p_id) {
		RD::Uniform u;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		u.binding = p_binding;
		u.append_id(p_id);
		uniforms.push_back(u);
	};
	add(0, buf_ground);
	add(1, buf_state);
	add(2, buf_flux);
	add(3, buf_occupied);
	add(4, buf_inflow);
	add(5, buf_added);
	uset = rd->uniform_set_create(uniforms, shader, 0);
}

void LiveWaterGPU::rt_run(int p_nx, int p_nz, const PackedFloat32Array &p_params, const PackedFloat32Array &p_ground, const PackedFloat32Array &p_state, bool p_zero_flux, const PackedFloat32Array &p_occupied, const PackedFloat32Array &p_inflow, const PackedFloat32Array &p_added, uint64_t p_ticket, bool p_sync) {
	_rt_compile();
	if (!compiled) {
		return;
	}
	_rt_ensure(p_nx, p_nz);
	RENDER_TIMESTAMP("Live water");
	const int n = p_nx * p_nz;
	if (p_ground.size() == n) {
		rd->buffer_update(buf_ground, 0, n * 4, p_ground.ptr());
	}
	if (p_state.size() == 4 * n) {
		rd->buffer_update(buf_state, 0, 4 * n * 4, p_state.ptr());
	}
	if (p_zero_flux) {
		rd->buffer_clear(buf_flux, 0, 4 * n * 4);
	}
	const bool bodies = p_occupied.size() == n;
	if (bodies) {
		rd->buffer_update(buf_occupied, 0, n * 4, p_occupied.ptr());
	}
	if (p_inflow.size() == n) {
		rd->buffer_update(buf_inflow, 0, n * 4, p_inflow.ptr());
	}
	const bool added = p_added.size() == n;
	if (added) {
		rd->buffer_update(buf_added, 0, n * 4, p_added.ptr());
	}
	const float *pr = p_params.ptr();
	const int steps = (int)pr[P_STEPS];
	Push push = {};
	push.nx = p_nx;
	push.nz = p_nz;
	push.dt = pr[P_DT];
	push.cell = pr[P_CELL];
	push.accel = pr[P_ACCEL];
	push.keep = pr[P_KEEP];
	push.rain = pr[P_RAIN];
	push.foam_speed = pr[P_FOAM_SPEED];
	const int base_flags = (int)pr[P_FLAGS] | (bodies ? FLAG_BODIES : 0) | (added ? FLAG_ADDED : 0);
	const uint32_t gx = (p_nx + 7) / 8;
	const uint32_t gz = (p_nz + 7) / 8;
	if (steps > 0) {
		RD::ComputeListID cl = rd->compute_list_begin();
		rd->compute_list_bind_compute_pipeline(cl, pipeline);
		rd->compute_list_bind_uniform_set(cl, uset, 0);
		for (int s = 0; s < steps; s++) {
			push.flags = base_flags | (s == 0 ? FLAG_FIRST : 0);
			for (int pass = 0; pass < 3; pass++) {
				push.pass_id = pass;
				rd->compute_list_set_push_constant(cl, &push, sizeof(push));
				rd->compute_list_dispatch(cl, gx, gz, 1);
				rd->compute_list_add_barrier(cl);
			}
		}
		rd->compute_list_end();
	}
	if (p_sync) {
		rt_on_read(rd->buffer_get_data(buf_state, 0, 5 * n * 4), p_ticket);
	} else {
		rd->buffer_get_data_async(buf_state, callable_mp(this, &LiveWaterGPU::rt_on_read).bind(p_ticket), 0, 5 * n * 4);
	}
	RENDER_TIMESTAMP("< Live water");
}

void LiveWaterGPU::rt_on_read(const PackedByteArray &p_data, uint64_t p_ticket) {
	const int n = p_data.size() / 20;
	// Each run's loss (the last fifth of the state), summed for every run so one whose state a newer read replaces
	// still counts.
	const float *lost = reinterpret_cast<const float *>(p_data.ptr()) + 4 * n;
	double sum = 0.0;
	for (int i = 0; i < n; i++) {
		sum += lost[i];
	}
	MutexLock lock(mutex);
	lost_since_take += sum;
	if (p_ticket < result_ticket) {
		return; // an older read landing late
	}
	result.resize(5 * n);
	memcpy(result.ptrw(), p_data.ptr(), result.size() * 4);
	result_ticket = p_ticket;
	ready = true;
}

void LiveWaterGPU::rt_free() {
	if (!rd) {
		return;
	}
	_rt_free_buffers();
	if (shader.is_valid()) {
		rd->free_rid(shader); // the pipeline with it
		shader = RID();
		pipeline = RID();
	}
	compiled = false;
	nx = nz = 0;
}
