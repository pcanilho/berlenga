/**************************************************************************/
/*  water_wake_solver.cpp                                                 */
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

#include "water_wake_solver.h"

#include "water_fft_rows.glsl.gen.h"
#include "water_wake.glsl.gen.h"
#include "water_wake_modes.glsl.gen.h"

#include "core/math/math_funcs.h"
#include "core/math/math_funcs_binary.h"
#include "core/object/callable_mp.h"
#include "servers/display/display_server.h"
#include "servers/rendering/rendering_device.h"
#include "servers/rendering/rendering_device_binds.h"
#include "servers/rendering/rendering_server.h"
#include "servers/rendering/rendering_server_globals.h"

namespace {
constexpr int PARAMS_BYTES = 128; // ivec4 grid, vec4 wave, cell, foam, track, spread, prof_a, prof_b (std140)
constexpr int READBACK_EVERY = 3; // physics ticks between height readbacks (at most one a step)
constexpr int MODES_PC_BYTES = 32; // water_wake_modes.glsl: ivec4 grid, vec4 step
constexpr int FFT_ROWS_MAX_N = 1024; // water_fft_rows.glsl's MAX_N

RID storage(RenderingDevice *p_rd, int p_bytes) {
	Vector<uint8_t> zeros;
	zeros.resize(MAX(p_bytes, 16));
	memset(zeros.ptrw(), 0, zeros.size());
	return p_rd->storage_buffer_create(zeros.size(), zeros);
}
} // namespace

void WaterWakeSolverGPU::rt_compile(Ref<WaterWakeSolverGPU> p_self) {
	if (rd == nullptr) {
		return;
	}
	Ref<RDShaderFile> sf;
	sf.instantiate();
	if (sf->parse_versions_from_text(water_wake_shader_glsl) != OK) {
		ERR_PRINT("WaterWakeSolver: the compute shader failed to compile.");
		return;
	}
	shader = rd->shader_create_from_spirv(sf->get_spirv_stages());
	ERR_FAIL_COND(shader.is_null());
	pipeline = rd->compute_pipeline_create(shader);

	// The dispersive step's two shaders. Without them the wake falls back to the wave equation.
	const char *srcs[2] = { water_fft_rows_shader_glsl, water_wake_modes_shader_glsl };
	RID *shaders[2] = { &shader_fft, &shader_modes };
	RID *pipelines[2] = { &pipeline_fft, &pipeline_modes };
	for (int i = 0; i < 2; i++) {
		Ref<RDShaderFile> f;
		f.instantiate();
		if (f->parse_versions_from_text(srcs[i]) != OK) {
			ERR_PRINT("WaterWakeSolver: a dispersive wake shader failed to compile.");
			continue;
		}
		*shaders[i] = rd->shader_create_from_spirv(f->get_spirv_stages());
		if (shaders[i]->is_valid()) {
			*pipelines[i] = rd->compute_pipeline_create(*shaders[i]);
		}
	}
}

void WaterWakeSolverGPU::rt_free_buffers() {
	if (rd == nullptr) {
		return;
	}
	built.clear();
	for (RID *r : { &uset_atob, &uset_btoa, &uset_post, &uset_rows, &uset_cols, &uset_modes }) {
		if (r->is_valid() && rd->uniform_set_is_valid(*r)) {
			rd->free_rid(*r);
		}
		*r = RID();
	}
	for (RID *r : { &buf_params, &buf_state_a, &buf_state_b, &buf_sources, &tex_height, &buf_spec_a, &buf_spec_b, &buf_spec_c, &buf_fft_rows_params, &buf_fft_cols_params, &buf_dummy_in, &buf_dummy_out }) {
		if (r->is_valid()) {
			rd->free_rid(*r);
			*r = RID();
		}
	}
}

void WaterWakeSolverGPU::rt_free(Ref<WaterWakeSolverGPU> p_self) {
	rt_free_buffers();
	if (rd == nullptr) {
		return;
	}
	for (RID *r : { &pipeline, &pipeline_fft, &pipeline_modes, &shader, &shader_fft, &shader_modes }) {
		if (r->is_valid()) {
			rd->free_rid(*r);
			*r = RID();
		}
	}
}

void WaterWakeSolverGPU::rt_build(Ref<WaterWakeSolverGPU> p_self, int p_n, bool p_dispersive) {
	if (rd == nullptr || shader.is_null()) {
		return;
	}
	rt_free_buffers();
	n = p_n;
	dispersive = p_dispersive && pipeline_fft.is_valid() && pipeline_modes.is_valid() && n <= FFT_ROWS_MAX_N && (n & (n - 1)) == 0;
	buf_params = rd->uniform_buffer_create(PARAMS_BYTES);
	buf_state_a = storage(rd, n * n * 16);
	buf_state_b = storage(rd, n * n * 16);
	buf_sources = storage(rd, (MAX_TICKS + MAX_TICKS * MAX_SOURCES) * 32);
	// The wake shader always binds the FFT field (binding 5); the wave equation leaves it alone.
	buf_spec_a = storage(rd, dispersive ? n * n * 8 : 16);

	RD::TextureFormat tf;
	tf.format = RD::DATA_FORMAT_R16G16B16A16_SFLOAT;
	tf.width = n;
	tf.height = n;
	tf.usage_bits = RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_CAN_UPDATE_BIT | RD::TEXTURE_USAGE_CAN_COPY_FROM_BIT;
	Vector<uint8_t> zeros;
	zeros.resize(n * n * 8); // rgba16f
	memset(zeros.ptrw(), 0, zeros.size());
	Vector<Vector<uint8_t>> data;
	data.push_back(zeros);
	tex_height = rd->texture_create(tf, RD::TextureView(), data);

	auto make_set = [&](RID p_in, RID p_out, RID p_spec) {
		Vector<RD::Uniform> u;
		RD::Uniform p;
		p.uniform_type = RD::UNIFORM_TYPE_UNIFORM_BUFFER;
		p.binding = 0;
		p.append_id(buf_params);
		u.push_back(p);
		const RID bufs[3] = { p_in, p_out, buf_sources };
		for (int i = 0; i < 3; i++) {
			RD::Uniform s;
			s.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
			s.binding = i + 1;
			s.append_id(bufs[i]);
			u.push_back(s);
		}
		RD::Uniform img;
		img.uniform_type = RD::UNIFORM_TYPE_IMAGE;
		img.binding = 4;
		img.append_id(tex_height);
		u.push_back(img);
		RD::Uniform sp;
		sp.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		sp.binding = 5;
		sp.append_id(p_spec);
		u.push_back(sp);
		return rd->uniform_set_create(u, shader, 0);
	};
	uset_atob = make_set(buf_state_a, buf_state_b, buf_spec_a);
	uset_btoa = make_set(buf_state_b, buf_state_a, buf_spec_a);
	a_is_current = true;

	if (dispersive) {
		buf_spec_b = storage(rd, n * n * 8);
		buf_spec_c = storage(rd, n * n * 8);
		buf_dummy_in = storage(rd, 16);
		buf_dummy_out = storage(rd, 16);
		int log2n = 0;
		while ((1 << log2n) < n) {
			log2n++;
		}
		auto fft_params = [&](int p_horiz) {
			RID b = rd->uniform_buffer_create(16);
			const int32_t vals[4] = { n, log2n, p_horiz, 0 };
			rd->buffer_update(b, 0, 16, vals);
			return b;
		};
		buf_fft_rows_params = fft_params(1);
		buf_fft_cols_params = fft_params(0);
		// One field through the batched row FFT (z = 1): the other three slots read and write a dummy.
		auto make_fft = [&](RID p_params, RID p_in, RID p_out) {
			Vector<RD::Uniform> u;
			RD::Uniform p;
			p.uniform_type = RD::UNIFORM_TYPE_UNIFORM_BUFFER;
			p.binding = 0;
			p.append_id(p_params);
			u.push_back(p);
			for (int i = 0; i < 8; i++) {
				RD::Uniform s;
				s.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
				s.binding = i + 1;
				s.append_id(i == 0 ? p_in : (i == 4 ? p_out : (i < 4 ? buf_dummy_in : buf_dummy_out)));
				u.push_back(s);
			}
			return rd->uniform_set_create(u, shader_fft, 0);
		};
		uset_rows = make_fft(buf_fft_rows_params, buf_spec_a, buf_spec_b);
		uset_cols = make_fft(buf_fft_cols_params, buf_spec_b, buf_spec_c);
		{
			Vector<RD::Uniform> u;
			const RID bufs[2] = { buf_spec_c, buf_spec_a };
			for (int i = 0; i < 2; i++) {
				RD::Uniform s;
				s.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
				s.binding = i;
				s.append_id(bufs[i]);
				u.push_back(s);
			}
			uset_modes = rd->uniform_set_create(u, shader_modes, 0);
		}
		// After the FFTs: the field is back in spec_c, the pass-1 state in B, the new state to A.
		uset_post = make_set(buf_state_b, buf_state_a, buf_spec_c);
	}
	{
		MutexLock lock(cache_mtx);
		height_cache.clear();
		height_top = 0.0f;
	}
	built.set();
}

void WaterWakeSolverGPU::rt_step(Ref<WaterWakeSolverGPU> p_self, PackedByteArray p_params, PackedFloat32Array p_sources, PackedByteArray p_modes, Vector2 p_origin, bool p_readback) {
	if (rd == nullptr || !built.is_set()) {
		return;
	}
	if (!local) {
		RENDER_TIMESTAMP("Water wakes");
	}
	rd->buffer_update(buf_params, 0, PARAMS_BYTES, p_params.ptr());
	if (!p_sources.is_empty()) {
		rd->buffer_update(buf_sources, 0, MIN(p_sources.size(), (MAX_TICKS + MAX_TICKS * MAX_SOURCES) * 8) * 4, p_sources.ptr());
	}
	const uint32_t groups = (uint32_t)((n + 7) / 8);
	int32_t pass[4] = { 0, 0, 0, 0 };
	// One compute list per dispatch: the render graph orders them by the buffers they share. (A barrier inside one
	// list re-applies the last push constant to the next pipeline, which the FFT, having none, rejects.)
	auto run = [&](RID p_pipeline, RID p_set, const void *p_pc, uint32_t p_pc_bytes, uint32_t p_gx, uint32_t p_gy) {
		RD::ComputeListID cl = rd->compute_list_begin();
		rd->compute_list_bind_compute_pipeline(cl, p_pipeline);
		rd->compute_list_bind_uniform_set(cl, p_set, 0);
		if (p_pc_bytes > 0) {
			rd->compute_list_set_push_constant(cl, p_pc, p_pc_bytes);
		}
		rd->compute_list_dispatch(cl, p_gx, p_gy, 1);
		rd->compute_list_end();
	};
	if (dispersive && p_modes.size() == MODES_PC_BYTES) {
		// Pass 1 (A -> B, field to spec_a), FFT, modes (back to spec_a), FFT, pass 2 (B -> A). A stays current.
		pass[0] = 1;
		run(pipeline, uset_atob, pass, sizeof(pass), groups, groups);
		for (int round = 0; round < 2; round++) {
			run(pipeline_fft, uset_rows, nullptr, 0, 1, n);
			run(pipeline_fft, uset_cols, nullptr, 0, 1, n);
			if (round == 0) {
				run(pipeline_modes, uset_modes, p_modes.ptr(), MODES_PC_BYTES, groups, groups);
			}
		}
		pass[0] = 2;
		run(pipeline, uset_post, pass, sizeof(pass), groups, groups);
		a_is_current = true;
	} else {
		run(pipeline, a_is_current ? uset_atob : uset_btoa, pass, sizeof(pass), groups, groups);
		a_is_current = !a_is_current;
	}
	if (p_readback) {
		const RID current = a_is_current ? buf_state_a : buf_state_b;
		rd->buffer_get_data_async(current, callable_mp(this, &WaterWakeSolverGPU::rt_on_readback).bind(p_self, p_origin), 0, n * n * 16);
	}
	if (local) {
		rd->submit();
		rd->sync();
	} else {
		RENDER_TIMESTAMP("< Water wakes");
	}
}

void WaterWakeSolverGPU::rt_on_readback(const PackedByteArray &p_data, Ref<WaterWakeSolverGPU> p_self, Vector2 p_origin) {
	const int count = p_data.size() / 16;
	Vector<float> h;
	h.resize(count);
	const float *src = (const float *)p_data.ptr();
	float *dst = h.ptrw();
	float top = 0.0f;
	for (int i = 0; i < count; i++) {
		dst[i] = src[i * 4];
		top = MAX(top, dst[i]);
	}
	MutexLock lock(cache_mtx);
	height_cache = h;
	height_top = top;
	cache_origin = p_origin;
}

/* ===================================================================== */

WaterWakeSolver::WaterWakeSolver() {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (rs == nullptr) {
		return;
	}
	gpu.instantiate();
	gpu->rd = rs->get_rendering_device();
	if (gpu->rd == nullptr) {
		if (!DisplayServer::can_create_rendering_device()) {
			gpu.unref();
			return;
		}
		gpu->rd = rs->create_local_rendering_device();
		if (gpu->rd == nullptr) {
			gpu.unref();
			return;
		}
		gpu->local = true;
	}
	_dispatch(callable_mp(gpu.ptr(), &WaterWakeSolverGPU::rt_compile).bind(gpu));
}

WaterWakeSolver::~WaterWakeSolver() {
	if (gpu.is_valid() && gpu->rd != nullptr) {
		if (gpu->local) {
			gpu->rt_free(gpu);
			memdelete(gpu->rd);
			gpu->rd = nullptr;
		} else {
			RenderingServer *rs = RenderingServer::get_singleton();
			rs->call_on_render_thread(callable_mp(gpu.ptr(), &WaterWakeSolverGPU::rt_free).bind(gpu));
			rs->sync();
		}
	}
	gpu.unref();
}

void WaterWakeSolver::_dispatch(const Callable &p_call) const {
	if (gpu.is_null()) {
		return;
	}
	if (gpu->local) {
		p_call.call();
	} else {
		RenderingServer::get_singleton()->call_on_render_thread(p_call);
	}
}

void WaterWakeSolver::build(int p_cells, float p_size, bool p_dispersive) {
	n = MAX(p_cells, 16);
	size = MAX(p_size, 1.0f);
	dispersive = p_dispersive && gpu.is_valid();
	if (dispersive) {
		// The FFT wants a power of two: round up, keeping the cell size.
		const int n2 = MIN((int)Math::next_power_of_2((uint32_t)n), FFT_ROWS_MAX_N);
		size *= (float)n2 / (float)n;
		n = n2;
	}
	have_origin = false;
	queued.clear();
	if (gpu.is_null()) {
		return; // no device (headless): the callable below would be built on a null object
	}
	_dispatch(callable_mp(gpu.ptr(), &WaterWakeSolverGPU::rt_build).bind(gpu, n, dispersive));
	if (gpu.is_valid() && !gpu->local) {
		// The texture RID must exist before the caller wraps it.
		RenderingServer::get_singleton()->sync();
	}
}

void WaterWakeSolver::queue_tick(const Tick &p_tick) {
	if (!is_built()) {
		return;
	}
	if (!queued.is_empty()) {
		const Tick &first = queued[0];
		// The dip's line in time holds while the hull moves less than about its half-beam.
		const float moved = MAX(p_tick.bow.distance_to(first.bow), p_tick.stern.distance_to(first.stern));
		if (!dispersive || queued.size() >= WaterWakeSolverGPU::MAX_TICKS || p_tick.delta != first.delta || moved > MAX(first.hull_half_beam, 2.0f * get_cell_size())) {
			flush();
		}
	}
	queued.push_back(p_tick);
}

void WaterWakeSolver::flush() {
	if (queued.is_empty() || !is_built()) {
		return;
	}
	const Vector<Tick> ticks = queued;
	queued.clear();
	const Tick &last = ticks[ticks.size() - 1];
	const float dx = get_cell_size();
	const float dt = CLAMP(last.delta, 1.0f / 240.0f, 1.0f / 20.0f);
	const Vector2i new_origin((int)Math::floor(last.center.x / dx) - n / 2, (int)Math::floor(last.center.y / dx) - n / 2);
	Vector2i shift;
	if (have_origin) {
		shift = new_origin - origin_cell;
		if (Math::abs(shift.x) >= n || Math::abs(shift.y) >= n) {
			shift = Vector2i(n, n); // teleported: start from still water
		}
	}
	origin_cell = new_origin;
	have_origin = true;

	// Two vec4 per tick, then two per source (water_wake.glsl's Sources).
	constexpr int HEAD = WaterWakeSolverGPU::MAX_TICKS * 8;
	int source_count = 0;
	for (const Tick &t : ticks) {
		source_count += int(MIN(t.sources.size(), int64_t(WaterWakeSolverGPU::MAX_SOURCES)));
	}
	PackedFloat32Array src;
	src.resize(HEAD + source_count * 8);
	float *sw = src.ptrw();
	memset(sw, 0, src.size() * sizeof(float));
	float deepest = 0.0f;
	int next = 0;
	for (int i = 0; i < ticks.size(); i++) {
		const Tick &t = ticks[i];
		const int count = int(MIN(t.sources.size(), int64_t(WaterWakeSolverGPU::MAX_SOURCES)));
		const float head[8] = { float(t.bow.x), float(t.bow.y), float(t.stern.x), float(t.stern.y), t.hull_foam, float(next), float(count), 0.0f };
		memcpy(sw + i * 8, head, sizeof(head));
		for (int j = 0; j < count; j++, next++) {
			const Source &s = t.sources[j];
			const float vals[8] = { float(s.world_xz.x), float(s.world_xz.y), s.radius, s.depth, s.foam, s.drift ? 1.0f : 0.0f, 0.0f, 0.0f };
			memcpy(sw + HEAD + next * 8, vals, sizeof(vals));
			deepest = MAX(deepest, s.depth);
		}
	}

	PackedByteArray params;
	params.resize(PARAMS_BYTES);
	uint8_t *w = params.ptrw();
	const int32_t grid[4] = { n, int32_t(ticks.size()), shift.x, shift.y };
	// The explicit scheme is stable up to 0.5; wave speed is capped to keep it there.
	const float k = MIN(last.wave_speed * last.wave_speed * dt * dt / (dx * dx), 0.45f);
	const float wave[4] = { k, last.damping * dt, last.border_damping * dt, last.border_width };
	const Vector2 origin = get_origin();
	const float cell[4] = { dx, CLAMP(6.0f * dt, 0.0f, 1.0f), float(origin.x), float(origin.y) };
	memcpy(w, grid, 16);
	memcpy(w + 16, wave, 16);
	memcpy(w + 32, cell, 16);
	const float foam[4] = { Math::exp(-dt / MAX(last.foam_persistence, 0.01f)), dt, last.foam_slope, last.foam_slope_gain };
	memcpy(w + 48, foam, 16);
	const float track[4] = { float(last.bow.x), float(last.bow.y), float(last.stern.x), float(last.stern.y) };
	memcpy(w + 64, track, 16);
	const float spread[4] = { last.foam_spread, last.foam_spread_falloff, last.hull_half_beam, deepest };
	memcpy(w + 80, spread, 16);
	float prof[8];
	for (int i = 0; i < 8; i++) {
		prof[i] = last.hull_profile.size() == 8 ? CLAMP(last.hull_profile[i], 0.0f, 1.0f) : -1.0f;
	}
	memcpy(w + 96, prof, 32);

	PackedByteArray modes;
	if (dispersive) {
		modes.resize(MODES_PC_BYTES);
		const int32_t mg[4] = { n, 0, 0, 0 };
		// Damping, and the grid filter: the shortest waves the grid holds lose 2/s more (k^4 below that). The exact
		// step loses nothing on its own, where the explicit wave equation smears its waves as it goes, so it takes
		// an eighth of the damping: at the default, the transverse waves still stand 50 m behind a boat.
		const float ms[4] = { float(Math::TAU / size), dt * float(ticks.size()), last.damping * 0.125f, 2.0f };
		memcpy(modes.ptrw(), mg, 16);
		memcpy(modes.ptrw() + 16, ms, 16);
	}
	const bool readback = steps == 0 || readback_ticks + ticks.size() >= READBACK_EVERY;
	readback_ticks = readback ? 0 : readback_ticks + ticks.size();
	steps++;
	_dispatch(callable_mp(gpu.ptr(), &WaterWakeSolverGPU::rt_step).bind(gpu, params, src, modes, origin, readback));
}

RID WaterWakeSolver::get_height_texture_rd_rid() const {
	return gpu.is_valid() ? gpu->tex_height : RID();
}

float WaterWakeSolver::get_highest() const {
	if (gpu.is_null()) {
		return 0.0f;
	}
	MutexLock lock(gpu->cache_mtx);
	return gpu->height_top;
}

float WaterWakeSolver::sample_height(const Vector2 &p_world_xz) const {
	if (gpu.is_null()) {
		return 0.0f;
	}
	MutexLock lock(gpu->cache_mtx);
	const Vector<float> &h = gpu->height_cache;
	if (h.size() != n * n) {
		return 0.0f;
	}
	const float dx = get_cell_size();
	const float gx = (p_world_xz.x - gpu->cache_origin.x) / dx - 0.5f;
	const float gz = (p_world_xz.y - gpu->cache_origin.y) / dx - 0.5f;
	if (gx < 0.0f || gz < 0.0f || gx > n - 1 || gz > n - 1) {
		return 0.0f;
	}
	const int x0 = MIN((int)gx, n - 2);
	const int z0 = MIN((int)gz, n - 2);
	const float fx = gx - x0;
	const float fz = gz - z0;
	const float a = Math::lerp(h[z0 * n + x0], h[z0 * n + x0 + 1], fx);
	const float b = Math::lerp(h[(z0 + 1) * n + x0], h[(z0 + 1) * n + x0 + 1], fx);
	// Same edge fade the water shader applies.
	const float u = MIN(MIN(gx, gz), MIN((float)(n - 1) - gx, (float)(n - 1) - gz)) / n;
	return Math::lerp(a, b, fz) * Math::smoothstep(0.0f, 0.1f, u);
}
