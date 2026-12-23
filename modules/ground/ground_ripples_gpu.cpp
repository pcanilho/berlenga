/**************************************************************************/
/*  ground_ripples_gpu.cpp                                                */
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

#include "ground_ripples_gpu.h"
#include "ground_ripples.glsl.gen.h"

#include "core/io/image.h"
#include "core/math/random_pcg.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "servers/rendering/rendering_device.h"
#include "servers/rendering/rendering_device_binds.h"
#include "servers/rendering/rendering_server.h"
#include "servers/rendering/rendering_server_globals.h"

namespace {
enum {
	MODE_SALT = 0,
	MODE_CREEP = 1,
	MODE_AVAL_X = 2,
	MODE_AVAL_Z = 3,
};
// Push constant, as ground_ripples.glsl's Push (std430: 12 scalars, then padded to 16 bytes).
struct Push {
	int32_t mode;
	int32_t n;
	float q;
	float d;
	float wind[2];
	float hop;
	float hop_gain;
	float hs;
	float inv_cell;
	float lim;
	int32_t reach;
};
static_assert(sizeof(Push) == 48, "push constant layout");
// The constants rt_run gets (the automaton's, flat): cell, hop, hop_gain, hop_saturation, q_ref, d_ref, tan_repose.
constexpr int CONSTS = 7;
} // namespace

bool GroundRipplesGPU::is_available() {
	RenderingServer *rs = RenderingServer::get_singleton();
	return rs && rs->get_rendering_device() != nullptr;
}

GroundRipplesGPU::GroundRipplesGPU() {
	RenderingServer *rs = RenderingServer::get_singleton();
	rd = rs ? rs->get_rendering_device() : nullptr;
}

static void _rt_free_rids(const Array &p_rids) {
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

GroundRipplesGPU::~GroundRipplesGPU() {
	// Dropped without shutdown(): what it still holds is freed on the render thread (uniform set and buffers before
	// the shader, which takes its pipeline with it).
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs || !rd || (!shader.is_valid() && !buf_h.is_valid())) {
		return;
	}
	Array rids;
	rids.push_back(uset);
	rids.push_back(buf_h);
	rids.push_back(buf_t);
	rids.push_back(buf_mask);
	rids.push_back(shader);
	rs->call_on_render_thread(callable_mp_static(&_rt_free_rids).bind(rids));
}

void GroundRipplesGPU::shutdown() {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs || !rd) {
		return;
	}
	rs->call_on_render_thread(callable_mp(this, &GroundRipplesGPU::rt_free));
	rs->sync();
}

bool GroundRipplesGPU::is_busy() const {
	MutexLock lock(mutex);
	return busy;
}

bool GroundRipplesGPU::take(PackedFloat32Array &r_h, uint64_t &r_ticket) {
	MutexLock lock(mutex);
	if (!ready) {
		return false;
	}
	r_h = result;
	r_ticket = result_ticket;
	ready = false;
	return true;
}

void GroundRipplesGPU::run(const PackedFloat32Array &p_h, const PackedFloat32Array &p_mask, int p_n, const GroundRipples &p_params, const PackedFloat32Array &p_q, Vector2 p_wind, uint64_t p_ticket, bool p_sync) {
	RenderingServer *rs = RenderingServer::get_singleton();
	ERR_FAIL_COND(p_n < 2 || p_h.size() != p_n * p_n || p_mask.size() != p_n * p_n);
	if (!rs || !rd || failed) {
		return;
	}
	PackedFloat32Array consts;
	consts.resize(CONSTS);
	float *c = consts.ptrw();
	c[0] = p_params.cell;
	c[1] = p_params.hop;
	c[2] = p_params.hop_gain;
	c[3] = p_params.hop_saturation;
	c[4] = p_params.q_ref;
	c[5] = p_params.d_ref;
	c[6] = p_params.tan_repose;
	{
		MutexLock lock(mutex);
		busy = true;
	}
	rs->call_on_render_thread(callable_mp(this, &GroundRipplesGPU::rt_run).bind(p_h, p_mask, p_n, consts, p_q, p_wind, p_ticket, p_sync));
	if (p_sync) {
		rs->sync();
	}
}

// ---------------------------------------------------------------------------------------------------------
// Render thread

void GroundRipplesGPU::_rt_compile() {
	if (compiled || failed) {
		return;
	}
	Ref<RDShaderFile> sf;
	sf.instantiate();
	if (sf->parse_versions_from_text(ground_ripples_shader_glsl) != OK) {
		ERR_PRINT("Ground ripples: the compute shader failed to compile; staying on the CPU.");
		failed = true;
		return;
	}
	shader = rd->shader_create_from_spirv(sf->get_spirv_stages());
	if (shader.is_null()) {
		ERR_PRINT("Ground ripples: the compute shader failed to build; staying on the CPU.");
		failed = true;
		return;
	}
	pipeline = rd->compute_pipeline_create(shader);
	compiled = pipeline.is_valid();
	failed = !compiled;
}

void GroundRipplesGPU::_rt_ensure(int p_n) {
	if (p_n == n && buf_h.is_valid()) {
		return;
	}
	RID *bufs[] = { &uset, &buf_h, &buf_t, &buf_mask };
	for (RID *b : bufs) {
		if (b->is_valid()) {
			rd->free_rid(*b);
		}
		*b = RID();
	}
	n = p_n;
	const int bytes = n * n * 4;
	buf_h = rd->storage_buffer_create(bytes);
	buf_t = rd->storage_buffer_create(bytes);
	buf_mask = rd->storage_buffer_create(bytes);
	Vector<RD::Uniform> uniforms;
	auto add = [&](int p_binding, RID p_id) {
		RD::Uniform u;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		u.binding = p_binding;
		u.append_id(p_id);
		uniforms.push_back(u);
	};
	add(0, buf_h);
	add(1, buf_t);
	add(2, buf_mask);
	uset = rd->uniform_set_create(uniforms, shader, 0);
}

void GroundRipplesGPU::rt_run(const PackedFloat32Array &p_h, const PackedFloat32Array &p_mask, int p_n, const PackedFloat32Array &p_consts, const PackedFloat32Array &p_q, Vector2 p_wind, uint64_t p_ticket, bool p_sync) {
	_rt_compile();
	if (!compiled || p_consts.size() != CONSTS) {
		MutexLock lock(mutex);
		busy = false;
		return;
	}
	_rt_ensure(p_n);
	const int bytes = p_n * p_n * 4;
	RENDER_TIMESTAMP("Ground ripples");
	rd->buffer_update(buf_h, 0, bytes, p_h.ptr());
	rd->buffer_update(buf_mask, 0, bytes, p_mask.ptr());
	const float *c = p_consts.ptr();
	Push push = {};
	push.n = p_n;
	push.wind[0] = (float)p_wind.x;
	push.wind[1] = (float)p_wind.y;
	push.hop = c[1];
	push.hop_gain = c[2];
	push.hs = c[3];
	push.inv_cell = 1.0f / c[0];
	push.lim = c[6] * c[0];
	// The hop runs from L0 - b hs to L0 + b hs (tanh), in cells, at least half a cell; the gather box is centred on
	// L0 upwind and reaches over that spread, the bilinear footprint and the rounding of its centre.
	const float l0 = c[1] / c[0];
	const float spread = MAX(c[2] * c[3] / c[0], l0 - MAX(l0 - c[2] * c[3] / c[0], 0.5f));
	push.reach = (int)Math::ceil(spread) + 2;
	const int groups = (p_n + 7) / 8;
	RD::ComputeListID cl = rd->compute_list_begin();
	rd->compute_list_bind_compute_pipeline(cl, pipeline);
	rd->compute_list_bind_uniform_set(cl, uset, 0);
	for (int s = 0; s < p_q.size(); s++) {
		const float q = p_q[s];
		if (q <= 0.0f) {
			continue;
		}
		push.q = q;
		push.d = MIN(c[5] * q / c[4], 0.9f);
		const int modes[4] = { MODE_SALT, MODE_CREEP, MODE_AVAL_X, MODE_AVAL_Z };
		for (int m : modes) {
			push.mode = m;
			rd->compute_list_set_push_constant(cl, &push, sizeof(push));
			rd->compute_list_dispatch(cl, groups, groups, 1);
			rd->compute_list_add_barrier(cl);
		}
	}
	rd->compute_list_end();
	if (p_sync) {
		const Vector<uint8_t> data = rd->buffer_get_data(buf_h, 0, bytes);
		rt_on_read(data, p_ticket);
	} else {
		rd->buffer_get_data_async(buf_h, callable_mp(this, &GroundRipplesGPU::rt_on_read).bind(p_ticket), 0, bytes);
	}
	RENDER_TIMESTAMP("< Ground ripples");
}

void GroundRipplesGPU::rt_on_read(const PackedByteArray &p_data, uint64_t p_ticket) {
	MutexLock lock(mutex);
	result.resize(p_data.size() / 4);
	memcpy(result.ptrw(), p_data.ptr(), result.size() * 4);
	result_ticket = p_ticket;
	ready = true;
	busy = false;
}

void GroundRipplesGPU::rt_free() {
	if (!rd) {
		return;
	}
	RID *bufs[] = { &uset, &buf_h, &buf_t, &buf_mask };
	for (RID *b : bufs) {
		if (b->is_valid()) {
			rd->free_rid(*b);
		}
		*b = RID();
	}
	if (shader.is_valid()) {
		rd->free_rid(shader); // the pipeline with it
		shader = RID();
		pipeline = RID();
	}
	compiled = false;
	n = 0;
}

// ---------------------------------------------------------------------------------------------------------
// Bench

static Ref<Image> _ripple_image(const LocalVector<float> &p_h, int p_n, float p_scale) {
	Vector<uint8_t> px;
	px.resize(p_n * p_n);
	uint8_t *w = px.ptrw();
	for (int i = 0; i < p_n * p_n; i++) {
		w[i] = (uint8_t)CLAMP(int(Math::round(127.5f + 127.5f * p_h[i] / p_scale)), 0, 255);
	}
	return Image::create_from_data(p_n, p_n, false, Image::FORMAT_L8, px);
}

Dictionary GroundRipplesGPU::compare_with_cpu(int p_n, int p_grow, int p_steps, int p_seed) {
	Dictionary out;
	ERR_FAIL_COND_V(p_n < 16 || p_steps < 1, out);
	ERR_FAIL_COND_V_MSG(!rd, out, "No RenderingDevice: run with a Vulkan or D3D12 driver (not --headless).");
	GroundRipples params;
	params.n = p_n;
	const Vector2 wind = Vector2(1.0f, 0.35f).normalized();
	LocalVector<float> h;
	GroundRipples::grow(h, p_n, params, wind, MAX(p_grow, 0), uint32_t(p_seed));
	// Patchy sand: a smooth mask from 0 to 1 (ripples stop at its edges), as the window's sand share.
	LocalVector<float> mask;
	mask.resize(p_n * p_n);
	for (int z = 0; z < p_n; z++) {
		for (int x = 0; x < p_n; x++) {
			const float a = Math::sin(Math::TAU * x / p_n) * Math::cos(Math::TAU * 2.0f * z / p_n);
			mask[z * p_n + x] = CLAMP(0.5f + 1.5f * a, 0.0f, 1.0f);
		}
	}
	LocalVector<float> cpu(h), tmp;
	PackedFloat32Array qs;
	const uint64_t c0 = OS::get_singleton()->get_ticks_usec();
	for (int s = 0; s < p_steps; s++) {
		GroundRipples::step_field(cpu, tmp, &mask, p_n, params, params.q_ref, wind);
		qs.push_back(params.q_ref);
	}
	const uint64_t c1 = OS::get_singleton()->get_ticks_usec();
	PackedFloat32Array ph, pm;
	ph.resize(p_n * p_n);
	pm.resize(p_n * p_n);
	memcpy(ph.ptrw(), h.ptr(), p_n * p_n * 4);
	memcpy(pm.ptrw(), mask.ptr(), p_n * p_n * 4);
	run(ph, pm, p_n, params, qs, wind, 1, true); // warm-up: compiles the pipeline
	PackedFloat32Array g;
	uint64_t ticket = 0;
	take(g, ticket);
	const uint64_t g0 = OS::get_singleton()->get_ticks_usec();
	run(ph, pm, p_n, params, qs, wind, 2, true);
	const uint64_t g1 = OS::get_singleton()->get_ticks_usec();
	if (!take(g, ticket) || g.size() != p_n * p_n) {
		out["error"] = "the GPU run gave nothing back";
		return out;
	}
	LocalVector<float> gpu;
	gpu.resize(p_n * p_n);
	memcpy(gpu.ptr(), g.ptr(), p_n * p_n * 4);
	double se = 0.0, sh = 0.0;
	float mx = 0.0f, amp = 0.0f;
	LocalVector<float> diff;
	diff.resize(p_n * p_n);
	for (int i = 0; i < p_n * p_n; i++) {
		const float d = gpu[i] - cpu[i];
		diff[i] = d;
		se += double(d) * d;
		sh += double(cpu[i]) * cpu[i];
		mx = MAX(mx, Math::abs(d));
		amp = MAX(amp, Math::abs(cpu[i]));
	}
	const Vector2 kc = GroundRipples::dominant_k(cpu, p_n, params.cell);
	const Vector2 kg = GroundRipples::dominant_k(gpu, p_n, params.cell);
	out["rms_diff"] = Math::sqrt(se / (p_n * p_n));
	out["max_diff"] = mx;
	out["rms_cpu"] = Math::sqrt(sh / (p_n * p_n));
	out["wavelength_cpu"] = kc.length() > 0.0f ? Math::TAU / kc.length() : 0.0f;
	out["wavelength_gpu"] = kg.length() > 0.0f ? Math::TAU / kg.length() : 0.0f;
	out["cpu_ms"] = (c1 - c0) / 1000.0;
	out["gpu_ms"] = (g1 - g0) / 1000.0;
	const float scale = MAX(amp, 1e-6f);
	out["cpu_image"] = _ripple_image(cpu, p_n, scale);
	out["gpu_image"] = _ripple_image(gpu, p_n, scale);
	out["diff_image"] = _ripple_image(diff, p_n, scale);
	return out;
}

void GroundRipplesGPU::_bind_methods() {
	ClassDB::bind_static_method("GroundRipplesGPU", D_METHOD("is_available"), &GroundRipplesGPU::is_available);
	ClassDB::bind_method(D_METHOD("compare_with_cpu", "n", "grow", "steps", "seed"), &GroundRipplesGPU::compare_with_cpu);
}
