/**************************************************************************/
/*  water_light_map.cpp                                                   */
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

#include "water_light_map.h"

#include "water_light_blur.glsl.gen.h"
#include "water_light_map.glsl.gen.h"
#include "water_light_mips.glsl.gen.h"
#include "water_light_slopes.glsl.gen.h"

#include "core/io/marshalls.h"
#include "core/math/random_pcg.h"
#include "core/object/callable_mp.h"
#include "servers/rendering/renderer_viewport.h"
#include "servers/rendering/rendering_device_binds.h"
#include "servers/rendering/rendering_server.h"
#include "servers/rendering/rendering_server_globals.h"

namespace {
constexpr float HEIGHTS[4] = { 0.25f, 0.70711f, 2.0f, 5.65685f }; // m over the water: BaseMaterial3D::get_water_light_shader_code() knows them
} // namespace

/* ===================================================================== */
/*  Render thread                                                         */
/* ===================================================================== */

bool WaterLightMapGPU::_rt_build() {
	RenderingDevice *rd = RD::get_singleton();
	const char *sources[4] = { water_light_slopes_shader_glsl, water_light_map_shader_glsl, water_light_mips_shader_glsl, water_light_blur_shader_glsl };
	const char *names[4] = { "Water light slopes", "Water light map", "Water light mips", "Water light blur" };
	for (int i = 0; i < 4; i++) {
		Ref<RDShaderFile> sf;
		sf.instantiate();
		ERR_FAIL_COND_V_MSG(sf->parse_versions_from_text(sources[i]) != OK, false, "WaterLightMap: a shader failed to compile.");
		shaders[i] = rd->shader_create_from_spirv(sf->get_spirv_stages());
		ERR_FAIL_COND_V(shaders[i].is_null(), false);
		rd->set_resource_name(shaders[i], names[i]);
	}

	RD::TextureFormat tf;
	tf.format = RD::DATA_FORMAT_R16G16B16A16_SFLOAT;
	tf.width = GRID;
	tf.height = GRID;
	tf.usage_bits = RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT;
	slopes = rd->texture_create(tf, RD::TextureView());
	tf.width = MAP;
	tf.height = MAP;
	blurred = rd->texture_create(tf, RD::TextureView());
	tf.mipmaps = LEVELS;
	tf.usage_bits |= RD::TEXTURE_USAGE_COLOR_ATTACHMENT_BIT | RD::TEXTURE_USAGE_CAN_COPY_FROM_BIT;
	map_rd = rd->texture_create(tf, RD::TextureView());
	ERR_FAIL_COND_V(slopes.is_null() || blurred.is_null() || map_rd.is_null(), false);
	rd->set_resource_name(slopes, "Water light slopes");
	rd->set_resource_name(blurred, "Water light blur");
	rd->set_resource_name(map_rd, "Water light map");
	for (int i = 0; i < LEVELS; i++) {
		levels[i] = rd->texture_create_shared_from_slice(RD::TextureView(), map_rd, 0, i);
	}
	framebuffer = rd->framebuffer_create({ levels[0] });

	waves = rd->uniform_buffer_create(WAVES * sizeof(uint32_t) * 2);
	Vector<uint8_t> none;
	none.resize_initialized(sizeof(float) * 4);
	lost = rd->storage_buffer_create(none.size(), none);

	Vector<uint8_t> index_data;
	index_data.resize(PIECE * PIECE * 6 * sizeof(uint16_t));
	uint16_t *iw = reinterpret_cast<uint16_t *>(index_data.ptrw());
	for (int y = 0; y < PIECE; y++) {
		for (int x = 0; x < PIECE; x++) {
			const uint16_t a = y * 16 + x; // as water_light_map.glsl counts them
			const uint16_t b = a + 16;
			for (uint16_t v : { a, b, uint16_t(a + 1), uint16_t(a + 1), b, uint16_t(b + 1) }) {
				*iw++ = v;
			}
		}
	}
	indices = rd->index_buffer_create(PIECE * PIECE * 6, RD::INDEX_BUFFER_FORMAT_UINT16, index_data);
	index_array = rd->index_array_create(indices, 0, PIECE * PIECE * 6);
	RD::SamplerState ss;
	ss.min_filter = RD::SAMPLER_FILTER_LINEAR;
	ss.mag_filter = RD::SAMPLER_FILTER_LINEAR;
	ss.repeat_u = RD::SAMPLER_REPEAT_MODE_REPEAT;
	ss.repeat_v = RD::SAMPLER_REPEAT_MODE_REPEAT;
	sampler = rd->sampler_create(ss);

	RD::PipelineColorBlendState blend;
	RD::PipelineColorBlendState::Attachment add;
	add.enable_blend = true;
	add.src_color_blend_factor = RD::BLEND_FACTOR_ONE;
	add.dst_color_blend_factor = RD::BLEND_FACTOR_ONE;
	add.src_alpha_blend_factor = RD::BLEND_FACTOR_ONE;
	add.dst_alpha_blend_factor = RD::BLEND_FACTOR_ONE;
	blend.attachments.push_back(add);
	const RD::FramebufferFormatID fb_format = rd->framebuffer_get_format(framebuffer);
	RD::PipelineSpecializationConstant even;
	even.constant_id = 0;
	even.type = RD::PIPELINE_SPECIALIZATION_CONSTANT_TYPE_BOOL;
	for (int i = 0; i < 2; i++) {
		even.bool_value = i == 1;
		pipelines[1 + i] = rd->render_pipeline_create(shaders[1], fb_format, RD::INVALID_ID, RD::RENDER_PRIMITIVE_TRIANGLES, RD::PipelineRasterizationState(), RD::PipelineMultisampleState(), RD::PipelineDepthStencilState(), blend, 0, 0, { even });
	}
	pipelines[0] = rd->compute_pipeline_create(shaders[0]);
	pipelines[3] = rd->compute_pipeline_create(shaders[2]);
	pipelines[4] = rd->compute_pipeline_create(shaders[3]);
	for (const RID &p : pipelines) {
		ERR_FAIL_COND_V(p.is_null(), false);
	}

	uniform_sets[0] = rd->uniform_set_create(Vector<RD::Uniform>({ RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 0, slopes), RD::Uniform(RD::UNIFORM_TYPE_UNIFORM_BUFFER, 1, waves) }), shaders[0], 0);
	uniform_sets[1] = rd->uniform_set_create(Vector<RD::Uniform>({ RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ sampler, slopes })), RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 1, lost) }), shaders[1], 0);
	for (int i = 0; i < 2; i++) {
		Vector<RD::Uniform> u;
		u.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ sampler, levels[i * 4] })));
		for (int j = 1; j <= 4; j++) {
			u.push_back(RD::Uniform(RD::UNIFORM_TYPE_IMAGE, j, levels[i * 4 + j]));
		}
		u.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 5, lost));
		uniform_sets[2 + i] = rd->uniform_set_create(u, shaders[2], 0);
	}
	for (int i = 0; i < 2; i++) { // there and back
		uniform_sets[4 + i] = rd->uniform_set_create(Vector<RD::Uniform>({ RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ sampler, i == 0 ? levels[0] : blurred })), RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 1, i == 0 ? blurred : levels[0]) }), shaders[3], 0);
	}
	map = RS::get_singleton()->texture_rd_create(map_rd);
	return true;
}

void WaterLightMapGPU::rt_draw(Ref<WaterLightMapGPU> p_self, const PackedByteArray &p_waves, const Vector3 &p_sun, float p_slope, float p_flux, RID p_scenario) {
	if (!RSG::viewport->has_3d_viewport(p_scenario)) {
		skipped.set();
		return;
	}
	RenderingDevice *rd = RD::get_singleton();
	if (!built) {
		built = true;
		if (!_rt_build()) {
			map = RID();
		}
	}
	if (map.is_null()) {
		return;
	}
	rd->buffer_update(waves, 0, p_waves.size(), p_waves.ptr());

	RENDER_TIMESTAMP("Water light");
	struct SlopesConstant {
		float sun[4];
		float slope;
		float cell;
		float pad[2];
	} slopes_constant = { { float(p_sun.x), float(p_sun.y), float(p_sun.z), PATCH }, p_slope, 1.0f / GRID, {} };
	RD::ComputeListID cl = rd->compute_list_begin();
	rd->compute_list_bind_compute_pipeline(cl, pipelines[0]);
	rd->compute_list_bind_uniform_set(cl, uniform_sets[0], 0);
	rd->compute_list_set_push_constant(cl, &slopes_constant, sizeof(slopes_constant));
	rd->compute_list_dispatch(cl, GRID / 8, GRID / 8, 1);
	rd->compute_list_end();

	struct MapConstant {
		float sun[4];
		float heights[4];
	} map_constant = { { float(p_sun.x), float(p_sun.y), float(p_sun.z), PATCH }, { HEIGHTS[0], HEIGHTS[1], HEIGHTS[2], HEIGHTS[3] } };
	Vector<Color> black;
	black.push_back(Color(0, 0, 0, 0));
	RD::DrawListID dl = rd->draw_list_begin(framebuffer, RD::DRAW_CLEAR_COLOR_0, black);
	rd->draw_list_bind_render_pipeline(dl, pipelines[2]);
	rd->draw_list_bind_uniform_set(dl, uniform_sets[1], 0);
	rd->draw_list_set_push_constant(dl, &map_constant, sizeof(map_constant));
	rd->draw_list_draw(dl, false, 1, 3);
	rd->draw_list_bind_render_pipeline(dl, pipelines[1]);
	rd->draw_list_bind_uniform_set(dl, uniform_sets[1], 0);
	rd->draw_list_bind_index_array(dl, index_array);
	rd->draw_list_set_push_constant(dl, &map_constant, sizeof(map_constant));
	rd->draw_list_draw(dl, true, (GRID / PIECE) * (GRID / PIECE) * 16); // four copies at four heights
	rd->draw_list_end();

	cl = rd->compute_list_begin();
	rd->compute_list_bind_compute_pipeline(cl, pipelines[4]);
	const float sun_up = -p_sun.y;
	for (int i = 0; i < 2; i++) {
		struct BlurConstant {
			float deviation[4];
			int32_t axis[2];
			float texel[2];
		} blur_constant = { {}, { i == 0, i == 1 }, { 1.0f / MAP, 1.0f / MAP } };
		// A disc's light varies about its middle by half its radius (the sun's: 0.266 degrees), across the ray; down on
		// the plane it is longer by the slant along the way the ray goes.
		const float along = (i == 0 ? p_sun.x : p_sun.z) * (i == 0 ? p_sun.x : p_sun.z) / (sun_up * sun_up); // tan^2 of the slant, this axis' share
		for (int j = 0; j < 4; j++) {
			const float across = HEIGHTS[j] / sun_up * 0.5f * Math::tan(Math::deg_to_rad(0.266f)) * (MAP / PATCH);
			blur_constant.deviation[j] = CLAMP(across * Math::sqrt(1.0f + along), 0.8f, 3.0f);
		}
		rd->compute_list_bind_uniform_set(cl, uniform_sets[4 + i], 0);
		rd->compute_list_set_push_constant(cl, &blur_constant, sizeof(blur_constant));
		rd->compute_list_dispatch(cl, MAP / 8, MAP / 8, 1);
		rd->compute_list_add_barrier(cl);
	}
	rd->compute_list_bind_compute_pipeline(cl, pipelines[3]);
	for (int i = 0; i < 2; i++) {
		const float mips_constant[4] = { p_flux, float(i), 0.0f, 0.0f };
		rd->compute_list_bind_uniform_set(cl, uniform_sets[2 + i], 0);
		rd->compute_list_set_push_constant(cl, mips_constant, sizeof(mips_constant));
		const uint32_t groups = i == 0 ? MAP / 16 : 1;
		rd->compute_list_dispatch(cl, groups, groups, 1);
		rd->compute_list_add_barrier(cl);
	}
	rd->compute_list_end();
	RENDER_TIMESTAMP("< Water light");
	ready.set();
}

void WaterLightMapGPU::rt_free(Ref<WaterLightMapGPU> p_self) {
	if (map.is_valid()) {
		RS::get_singleton()->free_rid(map);
		map = RID();
	}
	RenderingDevice *rd = RD::get_singleton();
	auto drop = [rd](RID &r_rid) {
		if (r_rid.is_valid()) {
			rd->free_rid(r_rid);
			r_rid = RID();
		}
	};
	// Uniform sets, pipelines, the framebuffer and the index array go with what they were made of.
	for (RID &r : shaders) {
		drop(r);
	}
	for (RID &r : levels) {
		drop(r);
	}
	for (RID *r : { &map_rd, &slopes, &blurred, &waves, &lost, &indices, &sampler }) {
		drop(*r);
	}
}

/* ===================================================================== */
/*  Main thread                                                           */
/* ===================================================================== */

WaterLightMap *WaterLightMap::owner = nullptr;

namespace {
constexpr float SHORTEST_WAVE = 0.3f; // m: shorter ones a harbour's surface film damps (Cox and Munk 1954)
constexpr double G = 9.81;

// The patch lies turned over the water, so its repeats do not line up with quays and hulls built along the axes. The
// receiving shader (BaseMaterial3D::get_water_light_shader_code()) turns the same way.
Vector2 to_patch(const Vector2 &p_v) {
	return Vector2(0.8f * p_v.x - 0.6f * p_v.y, 0.6f * p_v.x + 0.8f * p_v.y);
}
} // namespace

// The patch's waves: of all that fit it, WAVES picked evenly along the running sum of what each adds to the surface's
// slope (importance sampling), so all carry the same slope and the picked ones follow the sea's own spectrum
// (JONSWAP, TMA's depth factor, cos^2 about the wind: water_spectrum_init.glsl).
void WaterLightMap::_draw_waves() {
	const double u = MAX(drawn_sea.wind_speed, 0.5f);
	const double fetch = MAX(drawn_sea.fetch, 1.0f);
	const double depth = MAX(drawn_sea.depth, 0.05f);
	const Vector2 wind = to_patch(drawn_sea.wind_direction).normalized();
	const double alpha = 0.076 * Math::pow(u * u / (fetch * G), 0.22);
	const double peak = 22.0 * Math::pow(G * G / (u * fetch), 1.0 / 3.0);
	const double dk = Math::TAU / WaterLightMapGPU::PATCH;
	const int reach = int(WaterLightMapGPU::PATCH / SHORTEST_WAVE);
	struct Mode {
		Vector2 across;
		double slope = 0.0;
		double frequency = 0.0;
	};
	LocalVector<Mode> modes;
	double total = 0.0;
	for (int y = -reach; y <= reach; y++) {
		for (int x = -reach; x <= reach; x++) {
			Mode m;
			m.across = Vector2(x, y);
			const double k = m.across.length() * dk;
			if (k < dk * 0.5 || k > Math::TAU / SHORTEST_WAVE) {
				continue;
			}
			const double c = m.across.dot(wind) * dk / k;
			if (c <= 0.0) {
				continue;
			}
			const double th = Math::tanh(MIN(k * depth, 20.0));
			const double w = Math::sqrt(G * k * th);
			const double dw_dk = G * (th + k * depth * (1.0 - th * th)) / (2.0 * w);
			const double sigma = w <= peak ? 0.07 : 0.09;
			const double r = Math::exp(-(w - peak) * (w - peak) / (2.0 * sigma * sigma * peak * peak));
			const double wh = w * Math::sqrt(depth / G);
			const double shallow = wh <= 1.0 ? 0.5 * wh * wh : (wh < 2.0 ? 1.0 - 0.5 * (2.0 - wh) * (2.0 - wh) : 1.0);
			const double s = alpha * G * G / Math::pow(w, 5.0) * Math::exp(-1.25 * Math::pow(peak / w, 4.0)) * Math::pow(3.3, r) * shallow;
			m.slope = s * dw_dk / k * (2.0 / Math::PI) * c * c * dk * dk * k * k;
			m.frequency = w;
			total += m.slope;
			modes.push_back(m);
		}
	}
	RandomPCG rng(7);
	const double at = rng.randd();
	double sum = 0.0;
	int count = 0;
	for (const Mode &m : modes) {
		sum += m.slope;
		while (count < WaterLightMapGPU::WAVES && (sum > (count + at) * total / WaterLightMapGPU::WAVES || &m == &modes[modes.size() - 1])) {
			Wave &w = waves[count++];
			w.across = m.across;
			w.frequency = m.frequency;
			w.phase = rng.randf() * float(Math::TAU);
		}
	}
	mean_square_slope = total;
}

// The share of the sun's light (on level ground) that the waves mirror upwards: Fresnel's reflection averaged over the
// slopes, a normal distribution (Cox and Munk 1954).
float WaterLightMap::_mirrored_share(float p_sun_up) const {
	const float sd = Math::sqrt(MAX(mean_square_slope, 1e-6f) * 0.5f);
	const float side = Math::sqrt(MAX(1.0f - p_sun_up * p_sun_up, 0.0f));
	float sum = 0.0f;
	float weights = 0.0f;
	for (int y = -8; y <= 8; y++) {
		for (int x = -8; x <= 8; x++) {
			const float gx = x * 0.375f;
			const float gy = y * 0.375f;
			const float weight = Math::exp(-0.5f * (gx * gx + gy * gy));
			weights += weight;
			const float inv = 1.0f / Math::sqrt(1.0f + sd * sd * (gx * gx + gy * gy)); // the normal's y
			const float c = MAX((p_sun_up + side * gx * sd) * inv, 0.0f); // the sun travels toward -x here
			const float up = 2.0f * c * inv - p_sun_up;
			if (up > 0.05f) {
				sum += weight * (0.02f + 0.98f * Math::pow(1.0f - c, 5.0f)) * c / (inv * p_sun_up);
			}
		}
	}
	return sum / weights;
}

void WaterLightMap::_send(const StringName &p_name, const Vector4 &p_value, Vector4 &r_sent) {
	if (p_value != r_sent) {
		r_sent = p_value;
		RS::get_singleton()->global_shader_parameter_set(p_name, p_value);
	}
}

void WaterLightMap::update(const Sea &p_sea, double p_time, const Vector3 &p_sun, const Color &p_light, float p_level, const Rect2 &p_bounds, float p_crest, RID p_scenario) {
	if (RD::get_singleton() == nullptr || (owner != nullptr && owner != this)) {
		return; // Compatibility, or another water's light is shown
	}
	owner = this;
	const float up = -p_sun.y;
	if (up < 0.03f || (p_light.r <= 0.0f && p_light.g <= 0.0f && p_light.b <= 0.0f)) {
		_send(SNAME("water_light_sun_light"), Vector4(), sent_light); // the sun is down
		return;
	}
	if (gpu.is_null()) {
		gpu.instantiate();
	}

	if (!(p_sea == sea) || mean_square_slope == 0.0f) {
		sea = p_sea;
		Sea stepped = p_sea;
		stepped.wind_speed = MAX(Math::round(p_sea.wind_speed), 1.0f);
		stepped.wind_direction = Vector2::from_angle(Math::round(p_sea.wind_direction.angle() * 12.0f / float(Math::PI)) * float(Math::PI) / 12.0f);
		stepped.amplitude = 1.0f;
		if (!(stepped == drawn_sea) || mean_square_slope == 0.0f) {
			drawn_sea = stepped;
			_draw_waves();
			last_time = -1.0;
		}
	}
	// No steeper than water under a film: Cox and Munk's (1954) slick surface.
	const float slope = MIN(mean_square_slope * MAX(sea.amplitude, 0.0f), 0.008f + 0.00156f * sea.wind_speed);
	const float flux = _mirrored_share(up);

	if (last_time != p_time || last_sun != p_sun || gpu->skipped.is_set()) {
		last_time = p_time;
		last_sun = p_sun;
		gpu->skipped.clear();
		PackedByteArray data;
		data.resize(sizeof(uint32_t) * 2 * WaterLightMapGPU::WAVES);
		uint8_t *w = data.ptrw();
		for (const Wave &wave : waves) {
			const uint32_t k = uint32_t(Math::make_half_float(wave.across.x)) | (uint32_t(Math::make_half_float(wave.across.y)) << 16);
			encode_uint32(k, w);
			encode_float(float(Math::fposmod(wave.phase - wave.frequency * p_time, Math::TAU)), w + 4);
			w += 8;
		}
		const Vector2 side = to_patch(Vector2(p_sun.x, p_sun.z));
		RS::get_singleton()->call_on_render_thread(callable_mp(gpu.ptr(), &WaterLightMapGPU::rt_draw).bind(gpu, data, Vector3(side.x, p_sun.y, side.y), Math::sqrt(2.0f * slope / WaterLightMapGPU::WAVES), flux, p_scenario));
	}
	if (!gpu->ready.is_set()) {
		return;
	}
	if (!map_sent) {
		map_sent = true;
		RS::get_singleton()->global_shader_parameter_set(SNAME("water_light_map"), gpu->map);
	}
	const Vector2 half = p_bounds.size * 0.5f;
	const Vector2 middle = p_bounds.position + half;
	_send(SNAME("water_light_bounds"), Vector4(middle.x, middle.y, half.x, half.y), sent_bounds);
	_send(SNAME("water_light_crest"), Vector4(p_crest, 0, 0, 0), sent_crest);
	_send(SNAME("water_light_ray"), Vector4(p_sun.x, up, p_sun.z, p_level), sent_sun);
	_send(SNAME("water_light_sun_light"), Vector4(p_light.r, p_light.g, p_light.b, flux), sent_light);
}

void WaterLightMap::clear() {
	RenderingServer *rs = RS::get_singleton();
	if (rs == nullptr) {
		gpu.unref();
		return;
	}
	if (owner == this) {
		owner = nullptr;
		_send(SNAME("water_light_sun_light"), Vector4(), sent_light);
		if (map_sent) {
			rs->global_shader_parameter_set(SNAME("water_light_map"), RID());
		}
	}
	// Another water may send its own before this one is back.
	sent_sun = sent_light = sent_bounds = sent_crest = Vector4();
	map_sent = false;
	last_time = -1.0;
	if (gpu.is_valid()) {
		rs->call_on_render_thread(callable_mp(gpu.ptr(), &WaterLightMapGPU::rt_free).bind(gpu));
		gpu.unref();
	}
}
