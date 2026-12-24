/**************************************************************************/
/*  render_raytracing_ray_cost.cpp                                        */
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

#include "render_raytracing_ray_cost.h"

#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "servers/rendering/renderer_rd/forward_clustered/render_raytracing.h"
#include "servers/rendering/renderer_rd/storage_rd/render_data_rd.h"
#include "servers/rendering/rendering_server_globals.h"

using namespace RendererSceneRenderImplementation;

int RTRayCost::wanted() {
	static const int value = OS::get_singleton()->get_environment("BERLENGA_PT_RAY_COST").strip_edges().to_int();
	return value;
}

void RTRayCost::_on_stats_read(const PackedByteArray &p_data) {
	static const char *set_names[RAY_SETS] = { "camera", "camera+sun", "camera+sun+sky", "+bounce1", "+bounce1_light", "+bounce2_light" };
	static const char *kind_names[RAY_KINDS] = { "camera", "sun", "sky", "bounce" };
	ERR_FAIL_COND(p_data.size() < int64_t(RAY_SETS * RAY_KINDS * STATS_STRIDE * sizeof(uint32_t)));
	const uint32_t *stats = reinterpret_cast<const uint32_t *>(p_data.ptr());
	for (uint32_t set = 0; set < RAY_SETS; set++) {
		String line = vformat("PT_RAY_COST %s:", set_names[set]);
		for (uint32_t kind = 0; kind < RAY_KINDS; kind++) {
			const uint32_t *s = stats + (set * RAY_KINDS + kind) * STATS_STRIDE;
			if (s[0] == 0) {
				continue;
			}
			const double rays = s[0];
			line += vformat(" %s rays %d hit %.1f%% within 0.1 m %.1f%% 1 m %.1f%% 10 m %.1f%%", kind_names[kind], int64_t(s[0]) * 64,
					100.0 * s[1] / rays, 100.0 * s[2] / rays, 100.0 * s[3] / rays, 100.0 * s[4] / rays);
			if (wanted() > 1) {
				line += vformat(" triangles on the way %.1f", s[5] / rays);
			}
			line += ";";
		}
		print_line(line);
	}
}

void RTRayCost::dispatch(RTViewportState *p_state, const RenderDataRD *p_render_data, const Size2i &p_size, RID p_traced) {
	RD *rd = RD::get_singleton();
	if (failed || p_state == nullptr || p_state->tlas.is_null() || p_traced.is_null() || !rd->has_feature(RD::SUPPORTS_RAY_QUERY)) {
		return;
	}
	if (!version.is_valid()) {
		Vector<String> modes;
		modes.push_back("\n");
		shader.initialize(modes);
		version = shader.version_create();
		version_shader = shader.version_get_shader(version, 0);
		pipeline = version_shader.is_valid() ? rd->compute_pipeline_create(version_shader) : RID();
		stats_buffer = rd->storage_buffer_create(RAY_SETS * RAY_KINDS * STATS_STRIDE * sizeof(uint32_t));
		failed = !pipeline.is_valid();
		ERR_FAIL_COND_MSG(failed, "BERLENGA_PT_RAY_COST: the shader did not compile.");
	}

	Vector<RD::Uniform> uniforms;
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_ACCELERATION_STRUCTURE, 0, p_state->tlas));
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 1, stats_buffer));
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_TEXTURE, 2, p_traced));
	RID uniform_set = rd->uniform_set_create(uniforms, version_shader, 0, /*p_linear_pool=*/true);
	ERR_FAIL_COND(!uniform_set.is_valid());

	// The camera's rays in the TLAS's space (world minus the anchor), a pixel's corner and its steps at distance 1.
	const RenderSceneDataRD *scene = p_render_data->scene_data;
	const Basis &basis = scene->cam_transform.basis;
	const Vector3 origin = scene->cam_transform.origin - p_state->rt_origin;
	const Size2 half = scene->cam_projection.get_viewport_half_extents();
	const real_t scale = scene->cam_orthogonal ? 1.0 : 1.0 / MAX(scene->cam_projection.get_z_near(), (real_t)1e-6);
	const Vector3 right = basis.get_column(0) * (half.x * scale);
	const Vector3 up = basis.get_column(1) * (half.y * scale);
	const Vector3 corner = (scene->cam_orthogonal ? Vector3() : -basis.get_column(2)) - right + up;
	const Vector3 step_x = right * (2.0 / p_size.x);
	const Vector3 step_y = up * (-2.0 / p_size.y);

	PushConstant push = {};
	auto store = [](float *r_to, const Vector3 &p_v, float p_w) {
		r_to[0] = p_v.x;
		r_to[1] = p_v.y;
		r_to[2] = p_v.z;
		r_to[3] = p_w;
	};
	store(push.origin, origin, scene->cam_orthogonal ? 1.0f : 0.0f);
	store(push.corner, corner, p_state->first_sun_radius);
	store(push.step_x, step_x, 0.0f);
	store(push.step_y, step_y, 0.0f);
	store(push.sun, p_state->first_sun_direction, p_state->first_sun_direction.is_zero_approx() ? 0.0f : 1.0f);
	push.size[0] = p_size.x;
	push.size[1] = p_size.y;
	push.frame = uint32_t(p_state->frame_counter);
	// The path tracer's masks (raytracing_common_inc.glsl, RT_VIS_MASK, RT_BOUNCE_MASK).
	const uint32_t tiny = p_state->shadow_groups.tiny_bit;
	push.mask_camera = 0x01u | tiny;
	push.mask_bounce = (0x01u | RT_SHADOW_GROUPS_MASK) & ~tiny;
	push.mask_shadow = p_state->first_sun_mask;
	push.count = wanted() > 1 ? 1 : 0;

	const bool read = frames++ % 60 == 30;
	if (read) {
		rd->buffer_clear(stats_buffer, 0, RAY_SETS * RAY_KINDS * STATS_STRIDE * sizeof(uint32_t));
	}
	static const char *names[RAY_SETS] = { "PT Ray Cost Camera", "PT Ray Cost Camera+Sun", "PT Ray Cost Camera+Sun+Sky", "PT Ray Cost +Bounce 1", "PT Ray Cost +Bounce 1 Light", "PT Ray Cost +Bounce 2 Light" };
	// First a single workgroup, which takes the wait for the trace; then a list a set, each waiting for the last.
	for (int32_t set = -1; set < int32_t(RAY_SETS); set++) {
		RENDER_TIMESTAMP(set < 0 ? "PT Ray Cost Wait" : names[set]);
		push.rays = MAX(set, 0);
		RD::ComputeListID list = rd->compute_list_begin();
		rd->compute_list_bind_compute_pipeline(list, pipeline);
		rd->compute_list_bind_uniform_set(list, uniform_set, 0);
		rd->compute_list_set_push_constant(list, &push, sizeof(push));
		rd->compute_list_dispatch_threads(list, set < 0 ? 1 : p_size.x, set < 0 ? 1 : p_size.y, 1);
		rd->compute_list_end();
	}
	RENDER_TIMESTAMP("PT Ray Cost End");
	if (read) {
		rd->buffer_get_data_async(stats_buffer, callable_mp_static(&RTRayCost::_on_stats_read));
	}
	rd->free_rid(uniform_set);
}

RTRayCost::~RTRayCost() {
	if (stats_buffer.is_valid()) {
		RD::get_singleton()->free_rid(stats_buffer);
	}
	if (version.is_valid()) {
		shader.version_free(version);
	}
}
