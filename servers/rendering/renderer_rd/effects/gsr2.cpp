/**************************************************************************/
/*  gsr2.cpp                                                              */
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

#include "gsr2.h"

#include "servers/rendering/renderer_compositor.h"
#include "servers/rendering/renderer_rd/framebuffer_cache_rd.h"
#include "servers/rendering/renderer_rd/storage_rd/material_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/texture_storage.h"
#include "servers/rendering/renderer_rd/uniform_set_cache_rd.h"
#include "servers/rendering/rendering_server_globals.h"

using namespace RendererRD;

GSR2::GSR2() {
	Vector<String> modes;
	modes.push_back("\n#define MODE_MOTION\n");
	modes.push_back("\n#define MODE_MOTION\n#define USE_OBJECT_MOTION\n");
	modes.push_back("\n#define MODE_CONVERT\n");
	modes.push_back("\n#define MODE_CONVERT\n#define USE_OBJECT_MOTION\n");
	convert_shader.initialize(modes);
	convert_shader_version = convert_shader.version_create();
	for (int i = 0; i < CONVERT_VARIANT_MAX; i++) {
		convert_pipelines[i].setup(convert_shader.version_get_shader(convert_shader_version, i), RD::RENDER_PRIMITIVE_TRIANGLES, RD::PipelineRasterizationState(), RD::PipelineMultisampleState(), RD::PipelineDepthStencilState(), RD::PipelineColorBlendState::create_disabled(), 0);
	}

	modes.clear();
	modes.push_back("\n");
	modes.push_back("\n#define USE_ALPHA\n");
	upscale_shader.initialize(modes);
	upscale_shader_version = upscale_shader.version_create();
	for (int i = 0; i < UPSCALE_VARIANT_MAX; i++) {
		upscale_pipelines[i].setup(upscale_shader.version_get_shader(upscale_shader_version, i), RD::RENDER_PRIMITIVE_TRIANGLES, RD::PipelineRasterizationState(), RD::PipelineMultisampleState(), RD::PipelineDepthStencilState(), RD::PipelineColorBlendState::create_disabled(), 0);
	}
}

GSR2::~GSR2() {
	for (int i = 0; i < CONVERT_VARIANT_MAX; i++) {
		convert_pipelines[i].clear();
	}
	convert_shader.version_free(convert_shader_version);
	for (int i = 0; i < UPSCALE_VARIANT_MAX; i++) {
		upscale_pipelines[i].clear();
	}
	upscale_shader.version_free(upscale_shader_version);
}

// The part of the internal size drawn this frame (dynamic resolution).
static Size2i _drawn_part(const Ref<RenderSceneBuffersRD> &p_render_buffers) {
	const Size2i internal_size = p_render_buffers->get_internal_size();
	const Size2i part = p_render_buffers->get_render_size();
	if (part.x <= 0 || part.y <= 0 || part.x > internal_size.x || part.y > internal_size.y) {
		return internal_size;
	}
	return part;
}

void GSR2::motion(Ref<RenderSceneBuffersRD> p_render_buffers, const Cameras &p_cameras, RID p_object_motion, RID p_destination) {
	_convert(p_render_buffers, p_cameras, p_object_motion, p_destination, p_object_motion.is_valid() ? CONVERT_VARIANT_MOTION_OBJECTS : CONVERT_VARIANT_MOTION);
}

void GSR2::convert(Ref<RenderSceneBuffersRD> p_render_buffers, const Cameras &p_cameras, RID p_object_motion, RID p_destination) {
	_convert(p_render_buffers, p_cameras, p_object_motion, p_destination, p_object_motion.is_valid() ? CONVERT_VARIANT_CONVERT_OBJECTS : CONVERT_VARIANT_CONVERT);
}

void GSR2::_convert(Ref<RenderSceneBuffersRD> p_render_buffers, const Cameras &p_cameras, RID p_object_motion, RID p_destination, ConvertVariant p_variant) {
	UniformSetCacheRD *uniform_set_cache = UniformSetCacheRD::get_singleton();
	ERR_FAIL_NULL(uniform_set_cache);
	MaterialStorage *material_storage = MaterialStorage::get_singleton();
	ERR_FAIL_NULL(material_storage);

	const Size2i internal_size = p_render_buffers->get_internal_size();
	const Size2i part = _drawn_part(p_render_buffers);

	ConvertPushConstant push_constant = {};
	push_constant.same_camera = p_cameras.same();
	if (!push_constant.same_camera) {
		Projection correction;
		correction.set_depth_correction(true); // To the depth buffer's values, and y down.
		Projection from_uv;
		from_uv.columns[0][0] = 2.0;
		from_uv.columns[1][1] = 2.0;
		from_uv.columns[3][0] = -1.0;
		from_uv.columns[3][1] = -1.0;
		// The cameras' positions are subtracted first: far from the origin their products would lose the small step between.
		const Basis prev_inverse = p_cameras.prev_transform.basis.inverse();
		const Transform3D to_previous(prev_inverse * p_cameras.transform.basis, prev_inverse.xform(p_cameras.transform.origin - p_cameras.prev_transform.origin));
		const Projection reprojection = from_uv.inverse() * correction * p_cameras.prev_projection * Projection(to_previous) * (correction * p_cameras.projection).inverse() * from_uv;
		MaterialStorage::store_camera(reprojection, push_constant.reprojection);
	}
	push_constant.texel_size[0] = 1.0f / float(internal_size.x);
	push_constant.texel_size[1] = 1.0f / float(internal_size.y);
	push_constant.part_texel_size[0] = 1.0f / float(part.x);
	push_constant.part_texel_size[1] = 1.0f / float(part.y);
	push_constant.part_max[0] = part.x - 1;
	push_constant.part_max[1] = part.y - 1;
	// The depth between two pixels of one surface grows with the size of a pixel (FSR 2's depth clip): 1.37e-05 times the
	// tangent of half the horizontal field of view and the diagonal.
	const real_t x_scale = Math::abs(p_cameras.projection.columns[0][0]);
	push_constant.depth_separation = 1.37e-05f * (x_scale > 0.0 ? float(1.0 / x_scale) : 1.0f) * float(Vector2(part).length());

	RID shader_rid = convert_shader.version_get_shader(convert_shader_version, p_variant);
	ERR_FAIL_COND(shader_rid.is_null());

	RID sampler = material_storage->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
	RD::Uniform u_depth(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, { sampler, p_render_buffers->get_depth_texture(0) });
	RID uniform_set;
	if (p_object_motion.is_valid()) {
		RD::Uniform u_motion(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 1, { sampler, p_object_motion });
		uniform_set = uniform_set_cache->get_cache(shader_rid, 0, u_depth, u_motion);
	} else {
		uniform_set = uniform_set_cache->get_cache(shader_rid, 0, u_depth);
	}

	RID dest_fb = FramebufferCacheRD::get_singleton()->get_cache(p_destination);
	RD::DrawListID draw_list = RD::get_singleton()->draw_list_begin(dest_fb, RD::DRAW_IGNORE_COLOR_0, Vector<Color>(), 1.0f, 0, Rect2(Point2(), part));
	RD::get_singleton()->draw_list_bind_render_pipeline(draw_list, convert_pipelines[p_variant].get_render_pipeline(RD::INVALID_ID, RD::get_singleton()->framebuffer_get_format(dest_fb), false, RD::get_singleton()->draw_list_get_current_pass()));
	RD::get_singleton()->draw_list_bind_uniform_set(draw_list, uniform_set, 0);
	RD::get_singleton()->draw_list_set_push_constant(draw_list, &push_constant, sizeof(ConvertPushConstant));
	RD::get_singleton()->draw_list_draw(draw_list, false, 1u, 3u);
	RD::get_singleton()->draw_list_end();
}

void GSR2::upscale(Ref<RenderSceneBuffersRD> p_render_buffers, const Params &p_params) {
	UniformSetCacheRD *uniform_set_cache = UniformSetCacheRD::get_singleton();
	ERR_FAIL_NULL(uniform_set_cache);
	MaterialStorage *material_storage = MaterialStorage::get_singleton();
	ERR_FAIL_NULL(material_storage);

	const Size2i part = _drawn_part(p_render_buffers);
	const Size2i target_size = p_render_buffers->get_target_size();

	UpscalePushConstant push_constant = {};
	push_constant.part_size[0] = float(part.x);
	push_constant.part_size[1] = float(part.y);
	push_constant.part_texel_size[0] = 1.0f / float(part.x);
	push_constant.part_texel_size[1] = 1.0f / float(part.y);
	push_constant.jitter[0] = p_params.jitter.x;
	push_constant.jitter[1] = p_params.jitter.y;
	push_constant.output_size[0] = float(target_size.x);
	push_constant.output_size[1] = float(target_size.y);
	push_constant.scale = float(target_size.x) / float(part.x);
	const float area_scale = (float(target_size.x) * float(target_size.y)) / (float(part.x) * float(part.y));
	push_constant.box_scale = MIN(20.0f, area_scale * area_scale * area_scale);
	push_constant.still_contribution = p_params.still ? 0.3f : 0.0f;
	push_constant.reset = p_params.reset;
	switch (p_render_buffers->get_base_data_format()) {
		case RD::DATA_FORMAT_B10G11R11_UFLOAT_PACK32: {
			push_constant.dither = DITHER_FLOAT_11_11_10;
		} break;
		case RD::DATA_FORMAT_A2B10G10R10_UNORM_PACK32: {
			push_constant.dither = DITHER_UNORM_10;
		} break;
		default: {
			push_constant.dither = DITHER_NONE;
		} break;
	}
	// Another pattern every frame, or each pixel's rounding would add up in the history ("Next Generation Post Processing
	// in Call of Duty: Advanced Warfare", Jimenez, SIGGRAPH 2014, for the step).
	push_constant.noise_offset = 5.588238f * float(RSG::rasterizer->get_frame_number() % 64);

	if (p_params.last_motion_edge.is_valid()) {
		push_constant.last_part[0] = p_params.last_part.x;
		push_constant.last_part[1] = p_params.last_part.y;
	}

	const UpscaleVariant variant = p_params.alpha ? UPSCALE_VARIANT_ALPHA : UPSCALE_VARIANT_COLOR;
	RID shader_rid = upscale_shader.version_get_shader(upscale_shader_version, variant);
	ERR_FAIL_COND(shader_rid.is_null());

	RID nearest = material_storage->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
	RID linear = material_storage->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
	RD::Uniform u_color(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, { nearest, p_params.color });
	RD::Uniform u_motion_edge(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 1, { nearest, p_params.motion_edge });
	RD::Uniform u_history(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 2, { linear, p_params.history });

	RD::Uniform u_last_motion_edge(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 3, { nearest, p_params.last_motion_edge.is_valid() ? p_params.last_motion_edge : TextureStorage::get_singleton()->texture_rd_get_default(TextureStorage::DEFAULT_RD_TEXTURE_BLACK) });

	RID dest_fb = FramebufferCacheRD::get_singleton()->get_cache(p_params.output);
	RD::DrawListID draw_list = RD::get_singleton()->draw_list_begin(dest_fb, RD::DRAW_IGNORE_COLOR_0);
	RD::get_singleton()->draw_list_bind_render_pipeline(draw_list, upscale_pipelines[variant].get_render_pipeline(RD::INVALID_ID, RD::get_singleton()->framebuffer_get_format(dest_fb), false, RD::get_singleton()->draw_list_get_current_pass()));
	RD::get_singleton()->draw_list_bind_uniform_set(draw_list, uniform_set_cache->get_cache(shader_rid, 0, u_color, u_motion_edge, u_history, u_last_motion_edge), 0);
	RD::get_singleton()->draw_list_set_push_constant(draw_list, &push_constant, sizeof(UpscalePushConstant));
	RD::get_singleton()->draw_list_draw(draw_list, false, 1u, 3u);
	RD::get_singleton()->draw_list_end();
}
