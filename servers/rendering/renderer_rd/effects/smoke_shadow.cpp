/**************************************************************************/
/*  smoke_shadow.cpp                                                      */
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

#include "smoke_shadow.h"

#include "core/config/project_settings.h"
#include "servers/rendering/renderer_rd/storage_rd/light_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/mesh_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/particles_storage.h"
#include "servers/rendering/renderer_rd/uniform_set_cache_rd.h"
#include "servers/rendering/rendering_server_globals.h"

using namespace RendererRD;

SmokeShadow::SmokeShadow() {
	Vector<String> modes;
	modes.push_back("\n"); // VARIANT_ONE_LAYER
	modes.push_back("\n#define MODE_FOURIER\n"); // VARIANT_FOURIER
	shader.initialize(modes);
	shader_version = shader.version_create();

	// Order independent: optical depth and its depth sum (or Fourier terms) add; One Layer's alpha, 1 - the front
	// depth, keeps the largest.
	for (int i = 0; i < VARIANT_MAX; i++) {
		const int attachments = i == VARIANT_FOURIER ? 2 : 1;
		RD::PipelineColorBlendState blend = RD::PipelineColorBlendState::create_disabled(attachments);
		for (int a = 0; a < attachments; a++) {
			RD::PipelineColorBlendState::Attachment &att = blend.attachments.write[a];
			att.enable_blend = true;
			att.src_color_blend_factor = RD::BLEND_FACTOR_ONE;
			att.dst_color_blend_factor = RD::BLEND_FACTOR_ONE;
			att.src_alpha_blend_factor = RD::BLEND_FACTOR_ONE;
			att.dst_alpha_blend_factor = RD::BLEND_FACTOR_ONE;
			if (i == VARIANT_ONE_LAYER) {
				att.alpha_blend_op = RD::BLEND_OP_MAXIMUM;
			}
		}
		pipelines[i].setup(shader.version_get_shader(shader_version, i), RD::RENDER_PRIMITIVE_TRIANGLES, RD::PipelineRasterizationState(), RD::PipelineMultisampleState(), RD::PipelineDepthStencilState(), blend, 0);
	}
}

SmokeShadow::~SmokeShadow() {
	_free_targets();
	shader.version_free(shader_version);
}

void SmokeShadow::_free_targets() {
	if (framebuffer.is_valid() && RD::get_singleton()->framebuffer_is_valid(framebuffer)) {
		RD::get_singleton()->free_rid(framebuffer);
	}
	framebuffer = RID();
	for (RID &tex : textures) {
		if (tex.is_valid()) {
			RD::get_singleton()->free_rid(tex);
		}
		tex = RID();
	}
	mode = MODE_DISABLED;
	size = 0;
}

void SmokeShadow::_ensure_targets(Mode p_mode, int p_size) {
	if (p_mode == mode && p_size == size && framebuffer.is_valid()) {
		return;
	}
	_free_targets();
	RD::TextureFormat tf;
	tf.format = RD::DATA_FORMAT_R16G16B16A16_SFLOAT; // blendable on every Vulkan device (required format feature)
	tf.width = p_size;
	tf.height = p_size;
	tf.usage_bits = RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_COLOR_ATTACHMENT_BIT;
	Vector<RID> attachments;
	const int count = p_mode == MODE_FOURIER ? 2 : 1;
	for (int i = 0; i < count; i++) {
		textures[i] = RD::get_singleton()->texture_create(tf, RD::TextureView());
		RD::get_singleton()->set_resource_name(textures[i], i == 0 ? "Smoke shadow A" : "Smoke shadow B");
		attachments.push_back(textures[i]);
	}
	framebuffer = RD::get_singleton()->framebuffer_create(attachments);
	mode = p_mode;
	size = p_size;
}

void SmokeShadow::render(const Transform3D &p_camera, const PagedArray<RID> &p_lights, const RendererSceneRender::SmokeShadowCaster *p_casters, uint32_t p_count) {
	LightStorage *light_storage = LightStorage::get_singleton();
	const Mode wanted = Mode(CLAMP(GLOBAL_GET_CACHED(int, "rendering/lights_and_shadows/smoke_shadows/mode"), 0, 2));
	if (wanted == MODE_DISABLED) {
		if (mode != MODE_DISABLED) {
			light_storage->directional_smoke_shadow_set(RID(), RID(), RID(), Transform3D(), 0, 0.0f);
			_free_targets();
		}
		return;
	}

	// The first directional light with shadows that lights the scene.
	RID light;
	Transform3D light_xform;
	for (uint32_t i = 0; i < p_lights.size(); i++) {
		const RID base = light_storage->light_instance_get_base_light(p_lights[i]);
		if (light_storage->light_get_type(base) == RSE::LIGHT_DIRECTIONAL && light_storage->light_has_shadow(base) && light_storage->light_directional_get_sky_mode(base) != RSE::LIGHT_DIRECTIONAL_SKY_MODE_SKY_ONLY) {
			light = base;
			light_xform = light_storage->light_instance_get_base_transform(p_lights[i]);
			break;
		}
	}
	const int map_size = CLAMP(int(GLOBAL_GET_CACHED(int, "rendering/lights_and_shadows/smoke_shadows/size")), 64, 4096);
	_ensure_targets(wanted, map_size);
	if (light.is_null() || p_count == 0) {
		light_storage->directional_smoke_shadow_set(RID(), textures[0], textures[1], Transform3D(), 0, 0.0f);
		return;
	}

	// Light space: u along the light's x, v along its y, depth along the way the light travels (-z).
	const Vector3 axis_u = light_xform.basis.get_column(0).normalized();
	const Vector3 axis_v = light_xform.basis.get_column(1).normalized();
	const Vector3 axis_d = -light_xform.basis.get_column(2).normalized();
	const real_t extent = MAX(real_t(GLOBAL_GET_CACHED(float, "rendering/lights_and_shadows/smoke_shadows/max_distance")), real_t(1.0)) * 2.0;
	// Centred on the camera, snapped to whole texels so the map does not shimmer as the camera moves.
	const real_t texel = extent / real_t(map_size);
	const real_t centre_u = Math::floor(p_camera.origin.dot(axis_u) / texel) * texel;
	const real_t centre_v = Math::floor(p_camera.origin.dot(axis_v) / texel) * texel;
	const real_t half = extent * 0.5;

	// Casters whose bounds reach the map, and the depth range they span (16-bit sums keep their precision).
	thread_local LocalVector<uint32_t> kept;
	kept.clear();
	real_t depth_min = Math::INF;
	real_t depth_max = -Math::INF;
	for (uint32_t i = 0; i < p_count; i++) {
		const AABB &aabb = p_casters[i].aabb;
		real_t u0 = Math::INF, u1 = -Math::INF, v0 = Math::INF, v1 = -Math::INF, d0 = Math::INF, d1 = -Math::INF;
		for (int c = 0; c < 8; c++) {
			const Vector3 p = aabb.get_endpoint(c);
			const real_t u = p.dot(axis_u), v = p.dot(axis_v), d = p.dot(axis_d);
			u0 = MIN(u0, u);
			u1 = MAX(u1, u);
			v0 = MIN(v0, v);
			v1 = MAX(v1, v);
			d0 = MIN(d0, d);
			d1 = MAX(d1, d);
		}
		if (u1 < centre_u - half || u0 > centre_u + half || v1 < centre_v - half || v0 > centre_v + half) {
			continue;
		}
		kept.push_back(i);
		depth_min = MIN(depth_min, d0);
		depth_max = MAX(depth_max, d1);
	}
	if (kept.is_empty()) {
		light_storage->directional_smoke_shadow_set(RID(), textures[0], textures[1], Transform3D(), 0, 0.0f);
		return;
	}
	const real_t depth_range = MAX(depth_max - depth_min, real_t(0.01));

	// World -> (u, v, depth) in 0..1.
	Transform3D world_to_map;
	world_to_map.basis.rows[0] = axis_u / extent;
	world_to_map.basis.rows[1] = axis_v / extent;
	world_to_map.basis.rows[2] = axis_d / depth_range;
	world_to_map.origin = Vector3(0.5 - centre_u / extent, 0.5 - centre_v / extent, -depth_min / depth_range);

	MeshStorage *mesh_storage = MeshStorage::get_singleton();
	ParticlesStorage *particles_storage = ParticlesStorage::get_singleton();
	const ShaderVariant variant = wanted == MODE_FOURIER ? VARIANT_FOURIER : VARIANT_ONE_LAYER;
	const RID shader_rd = shader.version_get_shader(shader_version, variant);

	Vector<Color> clear;
	clear.push_back(Color(0, 0, 0, 0));
	if (wanted == MODE_FOURIER) {
		clear.push_back(Color(0, 0, 0, 0));
	}
	// Timestamps around the pass: docs/bench/smoke_shadows prints the pass time (SMOKE_SHADOW_PASS).
	RENDER_TIMESTAMP_MEASURED("Smoke Shadow Begin");
	RD::get_singleton()->draw_command_begin_label("Smoke shadow");
	RD::DrawListID draw_list = RD::get_singleton()->draw_list_begin(framebuffer, RD::DRAW_CLEAR_COLOR_ALL, clear);
	RD::get_singleton()->draw_list_bind_render_pipeline(draw_list, pipelines[variant].get_render_pipeline(RD::INVALID_ID, RD::get_singleton()->framebuffer_get_format(framebuffer)));

	for (uint32_t index : kept) {
		const RendererSceneRender::SmokeShadowCaster &caster = p_casters[index];
		PushConstant push = {};
		RID records;
		RID mesh;
		uint32_t instances = 1;
		push.color_offset = 0xFFFFFFFF;
		Transform3D xform = caster.transform;
		if (caster.type == RSE::INSTANCE_PARTICLES) {
			if (!particles_storage->particles_is_using_local_coords(caster.base)) {
				xform = Transform3D(); // their records are in world space, as the scene pass takes them
			}
			records = particles_storage->particles_get_instance_buffer(caster.base);
			uint32_t trail_divisor = 1;
			instances = particles_storage->particles_get_amount(caster.base, trail_divisor);
			uint32_t current = 0, previous = 0;
			particles_storage->particles_get_instance_buffer_motion_vectors_offsets(caster.base, current, previous);
			push.base_instance = current;
			push.stride = 20; // particles_copy.glsl: 3D transform rows, colour, custom (vec4s)
			push.color_offset = 12;
			if (particles_storage->particles_get_draw_passes(caster.base) > 0) {
				mesh = particles_storage->particles_get_draw_pass_mesh(caster.base, 0);
			}
		} else if (caster.type == RSE::INSTANCE_MULTIMESH) {
			if (mesh_storage->multimesh_get_transform_format(caster.base) != RSE::MULTIMESH_TRANSFORM_3D) {
				continue;
			}
			records = mesh_storage->multimesh_get_gpu_buffer(caster.base);
			instances = mesh_storage->multimesh_get_instances_to_draw(caster.base);
			push.base_instance = mesh_storage->multimesh_get_current_instance_offset(caster.base);
			push.stride = mesh_storage->multimesh_get_stride(caster.base);
			if (mesh_storage->multimesh_uses_colors(caster.base)) {
				push.color_offset = mesh_storage->multimesh_get_color_offset(caster.base);
			}
			mesh = mesh_storage->multimesh_get_mesh(caster.base);
		} else {
			mesh = caster.base;
		}
		if (instances == 0 || (caster.type != RSE::INSTANCE_MESH && records.is_null())) {
			continue;
		}
		if (records.is_valid()) {
			push.flags = 1; // FLAG_HAS_RECORDS
		} else {
			records = mesh_storage->get_default_rd_storage_buffer();
		}

		// The splat's radius: half the mesh's longest side (a 1 m quad puffs 0.5 m around its centre), times the
		// caster's own scale; each record's scale multiplies it in the shader.
		const real_t mesh_radius = mesh.is_valid() ? 0.5 * mesh_storage->mesh_get_aabb(mesh).get_longest_axis_size() : real_t(0.5);
		const Basis &b = xform.basis;
		const real_t caster_scale = (b.get_column(0).length() + b.get_column(1).length() + b.get_column(2).length()) / 3.0;
		push.radius_uv = float(mesh_radius * caster_scale / extent);
		push.radius_depth = float(mesh_radius * caster_scale / depth_range);
		push.density = caster.density;

		const Transform3D to_map = world_to_map * xform;
		float *rows[3] = { push.to_map_u, push.to_map_v, push.to_map_w };
		for (int r = 0; r < 3; r++) {
			rows[r][0] = float(to_map.basis.rows[r].x);
			rows[r][1] = float(to_map.basis.rows[r].y);
			rows[r][2] = float(to_map.basis.rows[r].z);
			rows[r][3] = float(to_map.origin[r]);
		}

		RD::Uniform u(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, records);
		RD::get_singleton()->draw_list_bind_uniform_set(draw_list, UniformSetCacheRD::get_singleton()->get_cache(shader_rd, 0, u), 0);
		RD::get_singleton()->draw_list_set_push_constant(draw_list, &push, sizeof(PushConstant));
		RD::get_singleton()->draw_list_draw(draw_list, false, instances, 6u);
	}
	RD::get_singleton()->draw_list_end();
	RD::get_singleton()->draw_command_end_label();
	RENDER_TIMESTAMP_MEASURED("Smoke Shadow End");

	light_storage->directional_smoke_shadow_set(light, textures[0], textures[1], world_to_map, wanted, float(depth_range));
}
