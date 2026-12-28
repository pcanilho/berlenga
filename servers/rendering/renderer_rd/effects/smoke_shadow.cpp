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
#include "servers/rendering/renderer_rd/storage_rd/mesh_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/particles_storage.h"
#include "servers/rendering/renderer_rd/uniform_set_cache_rd.h"
#include "servers/rendering/rendering_server_globals.h"

using namespace RendererRD;

SmokeShadow::SmokeShadow() {
	Vector<String> modes;
	modes.push_back("\n"); // VARIANT_ONE_LAYER
	modes.push_back("\n#define MODE_FOURIER\n"); // VARIANT_FOURIER
	modes.push_back("\n#define MODE_LAMP\n"); // VARIANT_LAMP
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
			if (i != VARIANT_FOURIER) {
				att.alpha_blend_op = RD::BLEND_OP_MAXIMUM;
			}
		}
		pipelines[i].setup(shader.version_get_shader(shader_version, i), RD::RENDER_PRIMITIVE_TRIANGLES, RD::PipelineRasterizationState(), RD::PipelineMultisampleState(), RD::PipelineDepthStencilState(), blend, 0);
	}
}

SmokeShadow::~SmokeShadow() {
	_free_targets();
	_free_lamp_target();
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

bool SmokeShadow::_get_caster_draw(const RendererSceneRender::SmokeShadowCaster &p_caster, CasterDraw &r_draw) {
	MeshStorage *mesh_storage = MeshStorage::get_singleton();
	ParticlesStorage *particles_storage = ParticlesStorage::get_singleton();
	RID mesh;
	r_draw.transform = p_caster.transform;
	if (p_caster.type == RSE::INSTANCE_PARTICLES) {
		if (!particles_storage->particles_is_using_local_coords(p_caster.base)) {
			r_draw.transform = Transform3D(); // Their records are in world space, as the scene pass takes them.
		}
		r_draw.records = particles_storage->particles_get_instance_buffer(p_caster.base);
		uint32_t trail_divisor = 1;
		r_draw.instances = particles_storage->particles_get_amount(p_caster.base, trail_divisor);
		uint32_t current = 0, previous = 0;
		particles_storage->particles_get_instance_buffer_motion_vectors_offsets(p_caster.base, current, previous);
		r_draw.base_instance = current;
		r_draw.stride = 20; // particles_copy.glsl: 3D transform rows, colour, custom (vec4s).
		r_draw.color_offset = 12;
		if (particles_storage->particles_get_draw_passes(p_caster.base) > 0) {
			mesh = particles_storage->particles_get_draw_pass_mesh(p_caster.base, 0);
		}
	} else if (p_caster.type == RSE::INSTANCE_MULTIMESH) {
		if (mesh_storage->multimesh_get_transform_format(p_caster.base) != RSE::MULTIMESH_TRANSFORM_3D) {
			return false;
		}
		r_draw.records = mesh_storage->multimesh_get_gpu_buffer(p_caster.base);
		r_draw.instances = mesh_storage->multimesh_get_instances_to_draw(p_caster.base);
		r_draw.base_instance = mesh_storage->multimesh_get_current_instance_offset(p_caster.base);
		r_draw.stride = mesh_storage->multimesh_get_stride(p_caster.base);
		if (mesh_storage->multimesh_uses_colors(p_caster.base)) {
			r_draw.color_offset = mesh_storage->multimesh_get_color_offset(p_caster.base);
		}
		mesh = mesh_storage->multimesh_get_mesh(p_caster.base);
	} else {
		mesh = p_caster.base;
	}
	if (r_draw.instances == 0 || (p_caster.type != RSE::INSTANCE_MESH && r_draw.records.is_null())) {
		return false;
	}
	if (r_draw.records.is_valid()) {
		r_draw.flags = 1; // FLAG_HAS_RECORDS
	} else {
		r_draw.records = mesh_storage->get_default_rd_storage_buffer();
	}

	// The splat's radius: half the mesh's longest side (a 1 m quad puffs 0.5 m around its centre), times the
	// caster's own scale; each record's scale multiplies it in the shader.
	const real_t mesh_radius = mesh.is_valid() ? 0.5 * mesh_storage->mesh_get_aabb(mesh).get_longest_axis_size() : real_t(0.5);
	const Basis &b = r_draw.transform.basis;
	r_draw.radius = mesh_radius * (b.get_column(0).length() + b.get_column(1).length() + b.get_column(2).length()) / 3.0;
	return true;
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
		CasterDraw draw;
		if (!_get_caster_draw(caster, draw)) {
			continue;
		}
		PushConstant push = {};
		push.stride = draw.stride;
		push.color_offset = draw.color_offset;
		push.base_instance = draw.base_instance;
		push.flags = draw.flags;
		push.radius_uv = float(draw.radius / extent);
		push.radius_depth = float(draw.radius / depth_range);
		push.density = caster.density;

		const Transform3D to_map = world_to_map * draw.transform;
		float *rows[3] = { push.to_map_u, push.to_map_v, push.to_map_w };
		for (int r = 0; r < 3; r++) {
			rows[r][0] = float(to_map.basis.rows[r].x);
			rows[r][1] = float(to_map.basis.rows[r].y);
			rows[r][2] = float(to_map.basis.rows[r].z);
			rows[r][3] = float(to_map.origin[r]);
		}

		RD::Uniform u(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, draw.records);
		RD::get_singleton()->draw_list_bind_uniform_set(draw_list, UniformSetCacheRD::get_singleton()->get_cache(shader_rd, 0, u), 0);
		RD::get_singleton()->draw_list_set_push_constant(draw_list, &push, sizeof(PushConstant));
		RD::get_singleton()->draw_list_draw(draw_list, false, draw.instances, 6u);
	}
	RD::get_singleton()->draw_list_end();
	RD::get_singleton()->draw_command_end_label();
	RENDER_TIMESTAMP_MEASURED("Smoke Shadow End");

	light_storage->directional_smoke_shadow_set(light, textures[0], textures[1], world_to_map, wanted, float(depth_range));
}

void SmokeShadow::_free_lamp_target() {
	if (lamp_framebuffer.is_valid() && RD::get_singleton()->framebuffer_is_valid(lamp_framebuffer)) {
		RD::get_singleton()->free_rid(lamp_framebuffer);
	}
	lamp_framebuffer = RID();
	if (lamp_texture.is_valid()) {
		RD::get_singleton()->free_rid(lamp_texture);
	}
	lamp_texture = RID();
	lamp_texture_size = Size2i();
}

void SmokeShadow::render_lamps(ObjectID p_view, const Transform3D &p_camera, const PagedArray<RID> &p_lights, const RendererSceneRender::SmokeShadowCaster *p_casters, uint32_t p_count, int p_max_lamps) {
	LightStorage *light_storage = LightStorage::get_singleton();
	constexpr uint32_t MAX_LAMPS = LightStorage::MAX_LAMP_SMOKE_SHADOWS;
	const uint32_t max_lamps = CLAMP(uint32_t(p_max_lamps), 1u, MAX_LAMPS);
	const uint64_t frame = RSG::rasterizer->get_frame_number();

	// This view's lamps; views not drawn for a while are forgotten.
	LampView *view = nullptr;
	for (uint32_t i = 0; i < lamp_views.size();) {
		if (lamp_views[i].id != p_view && lamp_views[i].frame + 60 < frame) {
			lamp_views.remove_at_unordered(i);
			continue;
		}
		i++;
	}
	for (LampView &v : lamp_views) {
		if (v.id == p_view) {
			view = &v;
		}
	}
	if (!view) {
		lamp_views.push_back(LampView());
		view = &lamp_views[lamp_views.size() - 1];
		view->id = p_view;
	}
	view->frame = frame;

	// The lamps that ask for a map and have smoke in reach, by how much of the screen they light and how strongly.
	struct Candidate {
		RID light_instance;
		real_t weight = 0.0;
		bool operator<(const Candidate &p_other) const { return weight > p_other.weight; }
	};
	thread_local LocalVector<Candidate> candidates;
	candidates.clear();
	for (uint32_t i = 0; i < p_lights.size() && p_count > 0; i++) {
		const RID base = light_storage->light_instance_get_base_light(p_lights[i]);
		const RSE::LightType type = light_storage->light_get_type(base);
		if ((type != RSE::LIGHT_OMNI && type != RSE::LIGHT_SPOT) || !light_storage->light_has_smoke_shadow(base)) {
			continue;
		}
		const Vector3 origin = light_storage->light_instance_get_base_transform(p_lights[i]).origin;
		const real_t range = MAX(real_t(light_storage->light_get_param(base, RSE::LIGHT_PARAM_RANGE)), real_t(0.001));
		bool reaches = false;
		for (uint32_t c = 0; c < p_count && !reaches; c++) {
			const AABB &aabb = p_casters[c].aabb;
			reaches = origin.distance_squared_to(origin.clamp(aabb.position, aabb.get_end())) < range * range;
		}
		if (!reaches) {
			continue;
		}
		Candidate candidate;
		candidate.light_instance = p_lights[i];
		const real_t distance = p_camera.origin.distance_to(origin);
		candidate.weight = Math::abs(light_storage->light_get_param(base, RSE::LIGHT_PARAM_ENERGY)) * light_storage->light_get_color(base).get_luminance() * range / MAX(distance, range * real_t(0.25));
		for (const LampSlot &slot : view->slots) {
			if (slot.light_instance == p_lights[i]) {
				candidate.weight *= 1.25; // Two lamps of the same weight don't trade a map back and forth.
			}
		}
		candidates.push_back(candidate);
	}
	candidates.sort();

	const float step = float(RSG::rasterizer->get_frame_delta_time()) / 0.5f; // A change of lamps fades over half a second.
	const uint32_t wanted = MIN(candidates.size(), max_lamps);
	for (uint32_t s = 0; s < MAX_LAMPS; s++) {
		LampSlot &slot = view->slots[s];
		if (slot.light_instance.is_null()) {
			continue;
		}
		int64_t rank = -1;
		for (uint32_t i = 0; i < candidates.size(); i++) {
			if (candidates[i].light_instance == slot.light_instance) {
				rank = i;
				break;
			}
		}
		if (rank < 0 || s >= max_lamps) {
			slot = LampSlot(); // Out of sight, switched off or out of the smoke.
		} else if (rank < int64_t(wanted)) {
			slot.fade = MIN(slot.fade + step, 1.0f);
		} else {
			slot.fade -= step;
			if (slot.fade <= 0.0f) {
				slot = LampSlot();
			}
		}
	}
	for (uint32_t i = 0; i < wanted; i++) {
		LampSlot *free_slot = nullptr;
		bool has_slot = false;
		for (uint32_t s = 0; s < max_lamps; s++) {
			LampSlot &slot = view->slots[s];
			has_slot = has_slot || slot.light_instance == candidates[i].light_instance;
			if (!free_slot && slot.light_instance.is_null()) {
				free_slot = &slot;
			}
		}
		if (!has_slot && free_slot) {
			free_slot->light_instance = candidates[i].light_instance;
			// A lamp that was lit without its shadow fades it in; one that just came into sight has it at once.
			free_slot->fade = view->waiting.has(candidates[i].light_instance) ? MIN(step, 1.0f) : 1.0f;
		}
	}
	view->waiting.clear();
	bool any = false;
	for (const Candidate &candidate : candidates) {
		bool has_slot = false;
		for (const LampSlot &slot : view->slots) {
			has_slot = has_slot || slot.light_instance == candidate.light_instance;
		}
		any = any || has_slot;
		if (!has_slot) {
			view->waiting.push_back(candidate.light_instance);
		}
	}
	if (!any) {
		light_storage->lamp_smoke_shadows_set(lamp_texture, nullptr);
		return;
	}

	// Two tiles across for each lamp: the half ahead of it and the half behind.
	const int tile = CLAMP(int(GLOBAL_GET_CACHED(int, "rendering/lights_and_shadows/smoke_shadows/lamp_size")), 64, 512);
	const Size2i wanted_size(tile * 2, tile * int(max_lamps));
	if (lamp_texture_size != wanted_size || lamp_framebuffer.is_null()) {
		_free_lamp_target();
		RD::TextureFormat tf;
		tf.format = RD::DATA_FORMAT_R16G16B16A16_SFLOAT; // As the sun's map: blendable on every Vulkan device.
		tf.width = wanted_size.x;
		tf.height = wanted_size.y;
		tf.usage_bits = RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_COLOR_ATTACHMENT_BIT;
		lamp_texture = RD::get_singleton()->texture_create(tf, RD::TextureView());
		RD::get_singleton()->set_resource_name(lamp_texture, "Lamp smoke shadows");
		lamp_framebuffer = RD::get_singleton()->framebuffer_create({ lamp_texture });
		lamp_texture_size = wanted_size;
	}

	thread_local LocalVector<CasterDraw> draws; // By caster; no instances: nothing to draw.
	draws.clear();
	for (uint32_t c = 0; c < p_count; c++) {
		CasterDraw draw;
		if (!_get_caster_draw(p_casters[c], draw)) {
			draw.instances = 0;
		}
		draws.push_back(draw);
	}

	const RID shader_rd = shader.version_get_shader(shader_version, VARIANT_LAMP);
	LightStorage::LampSmokeShadow lamps[MAX_LAMPS];
	Vector<Color> clear;
	clear.push_back(Color(0, 0, 0, 0));
	// Timestamps around the pass: docs/bench/smoke_shadows prints the pass time.
	RENDER_TIMESTAMP_MEASURED("Lamp Smoke Shadows Begin");
	RD::get_singleton()->draw_command_begin_label("Lamp smoke shadows");
	RD::DrawListID draw_list = RD::get_singleton()->draw_list_begin(lamp_framebuffer, RD::DRAW_CLEAR_COLOR_ALL, clear);
	RD::get_singleton()->draw_list_bind_render_pipeline(draw_list, pipelines[VARIANT_LAMP].get_render_pipeline(RD::INVALID_ID, RD::get_singleton()->framebuffer_get_format(lamp_framebuffer)));

	for (uint32_t s = 0; s < max_lamps; s++) {
		const LampSlot &slot = view->slots[s];
		if (slot.light_instance.is_null()) {
			continue;
		}
		const RID base = light_storage->light_instance_get_base_light(slot.light_instance);
		const Transform3D light_transform = light_storage->light_instance_get_base_transform(slot.light_instance);
		const real_t range = MAX(real_t(light_storage->light_get_param(base, RSE::LIGHT_PARAM_RANGE)), real_t(0.001));
		const real_t half_angle = light_storage->light_get_param(base, RSE::LIGHT_PARAM_SPOT_ANGLE);

		LightStorage::LampSmokeShadow &lamp = lamps[s];
		lamp.light_instance = slot.light_instance;
		lamp.fade = slot.fade * slot.fade * (3.0f - 2.0f * slot.fade);
		// A spot light fills the first tile with its cone, up to where that would spread its middle too thin. An omni
		// light's map keeps the world's axes, so it doesn't crawl as the lamp turns.
		const bool one_tile = light_storage->light_get_type(base) == RSE::LIGHT_SPOT && half_angle <= 75.0;
		if (one_tile) {
			lamp.cone_scale = 1.0 / Math::tan(Math::deg_to_rad(MAX(half_angle, real_t(1.0)) * real_t(0.5)));
		}
		Transform3D lamp_transform(light_storage->light_get_type(base) == RSE::LIGHT_SPOT ? light_transform.basis.orthonormalized() : Basis(), light_transform.origin);
		const Transform3D world_to_lamp = lamp_transform.affine_inverse();
		lamp.world_to_lamp = world_to_lamp.basis;

		for (int side = 0; side < (one_tile ? 1 : 2); side++) {
			RD::get_singleton()->draw_list_set_viewport(draw_list, Rect2(side * tile, int(s) * tile, tile, tile));
			for (uint32_t c = 0; c < p_count; c++) {
				const CasterDraw &draw = draws[c];
				const AABB &aabb = p_casters[c].aabb;
				if (draw.instances == 0 || light_transform.origin.distance_squared_to(light_transform.origin.clamp(aabb.position, aabb.get_end())) >= range * range) {
					continue;
				}
				LampPushConstant push = {};
				const Transform3D to_lamp = world_to_lamp * draw.transform;
				for (int r = 0; r < 3; r++) {
					push.to_lamp[r][0] = float(to_lamp.basis.rows[r].x);
					push.to_lamp[r][1] = float(to_lamp.basis.rows[r].y);
					push.to_lamp[r][2] = float(to_lamp.basis.rows[r].z);
					push.to_lamp[r][3] = float(to_lamp.origin[r]);
				}
				push.stride = draw.stride;
				push.color_offset = draw.color_offset;
				push.base_instance = draw.base_instance;
				push.flags = draw.flags;
				push.radius = float(draw.radius);
				push.density = p_casters[c].density;
				push.inv_range = float(1.0 / range);
				push.side = side == 0 ? -1.0f : 1.0f;
				// Two texels of guard on every side (smoke_shadow_lamps_inc.glsl).
				push.to_ndc = (one_tile ? lamp.cone_scale : 1.0f) * (1.0f - 4.0f / float(tile));
				// One and a half texels in the middle of the tile, where a texel covers most: 4 / (tile * to_ndc) radians.
				push.min_angle = 1.5f * 4.0f / (float(tile) * push.to_ndc);

				RD::Uniform u(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, draw.records);
				RD::get_singleton()->draw_list_bind_uniform_set(draw_list, UniformSetCacheRD::get_singleton()->get_cache(shader_rd, 0, u), 0);
				RD::get_singleton()->draw_list_set_push_constant(draw_list, &push, sizeof(LampPushConstant));
				RD::get_singleton()->draw_list_draw(draw_list, false, draw.instances, 6u);
			}
		}
	}
	RD::get_singleton()->draw_list_end();
	RD::get_singleton()->draw_command_end_label();
	RENDER_TIMESTAMP_MEASURED("Lamp Smoke Shadows End");

	light_storage->lamp_smoke_shadows_set(lamp_texture, lamps);
}
