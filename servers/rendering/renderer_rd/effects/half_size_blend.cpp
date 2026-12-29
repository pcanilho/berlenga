/**************************************************************************/
/*  half_size_blend.cpp                                                   */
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

#include "half_size_blend.h"

#include "servers/rendering/renderer_rd/renderer_compositor_rd.h"
#include "servers/rendering/renderer_rd/storage_rd/material_storage.h"
#include "servers/rendering/renderer_rd/uniform_set_cache_rd.h"

using namespace RendererRD;

HalfSizeBlend::HalfSizeBlend() {
	Vector<String> modes;
	modes.push_back("\n#define MODE_DEPTH\n");
	modes.push_back("\n#define MODE_BLEND\n");
	modes.push_back("\n#define USE_MULTIVIEW\n#define MODE_DEPTH\n");
	modes.push_back("\n#define USE_MULTIVIEW\n#define MODE_BLEND\n");
	shader.initialize(modes);
	if (!RendererCompositorRD::get_singleton()->is_xr_enabled()) {
		shader.set_variant_enabled(MODE_DEPTH_MULTIVIEW, false);
		shader.set_variant_enabled(MODE_BLEND_MULTIVIEW, false);
	}
	shader_version = shader.version_create();

	RD::PipelineDepthStencilState write_depth;
	write_depth.enable_depth_test = true;
	write_depth.enable_depth_write = true;
	write_depth.depth_compare_operator = RD::COMPARE_OP_ALWAYS;
	RD::PipelineColorBlendState::Attachment no_color;
	no_color.write_r = no_color.write_g = no_color.write_b = no_color.write_a = false;
	RD::PipelineColorBlendState depth_only;
	depth_only.attachments.push_back(no_color);

	// What the half-size pass holds: light added, and the share of the picture it covers.
	RD::PipelineColorBlendState::Attachment over;
	over.enable_blend = true;
	over.src_color_blend_factor = RD::BLEND_FACTOR_ONE;
	over.dst_color_blend_factor = RD::BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
	over.src_alpha_blend_factor = RD::BLEND_FACTOR_ONE;
	over.dst_alpha_blend_factor = RD::BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
	RD::PipelineColorBlendState premultiplied;
	premultiplied.attachments.push_back(over);
	RD::PipelineRasterizationState every_pixel;
	every_pixel.full_rate_shading = true; // Drawn in the colour pass, under its shading rates.

	for (int i = 0; i < MODE_MAX; i++) {
		if (!shader.is_variant_enabled(i)) {
			continue;
		}
		const bool depth = i == MODE_DEPTH || i == MODE_DEPTH_MULTIVIEW;
		pipelines[i].setup(shader.version_get_shader(shader_version, i), RD::RENDER_PRIMITIVE_TRIANGLES, depth ? RD::PipelineRasterizationState() : every_pixel, RD::PipelineMultisampleState(), depth ? write_depth : RD::PipelineDepthStencilState(), depth ? depth_only : premultiplied);
	}

	pipelines[MODE_DEPTH].get_render_pipeline(RD::INVALID_ID, framebuffer_format(1));
	if (shader.is_variant_enabled(MODE_DEPTH_MULTIVIEW)) {
		pipelines[MODE_DEPTH_MULTIVIEW].get_render_pipeline(RD::INVALID_ID, framebuffer_format(2));
	}
}

HalfSizeBlend::~HalfSizeBlend() {
	for (PipelineCacheRD &pipeline : pipelines) {
		pipeline.clear();
	}
	shader.version_free(shader_version);
}

RD::FramebufferFormatID HalfSizeBlend::framebuffer_format(uint32_t p_view_count) {
	Vector<RD::AttachmentFormat> attachments;
	RD::AttachmentFormat attachment;
	attachment.format = COLOR_FORMAT;
	attachment.usage_flags = COLOR_USAGE;
	attachments.push_back(attachment);
	attachment.format = DEPTH_FORMAT;
	attachment.usage_flags = DEPTH_USAGE;
	attachments.push_back(attachment);

	RD::FramebufferPass pass;
	pass.color_attachments.push_back(0);
	pass.depth_attachment = 1;
	return RD::get_singleton()->framebuffer_format_create_multipass(attachments, Vector<RD::FramebufferPass>({ pass }), p_view_count);
}

void HalfSizeBlend::prepare_blend(RD::FramebufferFormatID p_fb_format, uint32_t p_view_count) {
	const int mode = p_view_count > 1 ? MODE_BLEND_MULTIVIEW : MODE_BLEND;
	if (shader.is_variant_enabled(mode)) {
		pipelines[mode].get_render_pipeline(RD::INVALID_ID, p_fb_format);
	}
}

void HalfSizeBlend::draw_depth(RD::DrawListID p_draw_list, RD::FramebufferFormatID p_fb_format, RID p_depth, uint32_t p_view_count, const Size2i &p_size, const Size2i &p_buffer_size) {
	UniformSetCacheRD *uniform_set_cache = UniformSetCacheRD::get_singleton();
	ERR_FAIL_NULL(uniform_set_cache);
	const int mode = p_view_count > 1 ? MODE_DEPTH_MULTIVIEW : MODE_DEPTH;
	const RID variant = shader.version_get_shader(shader_version, mode);
	ERR_FAIL_COND(variant.is_null());

	const RID nearest = MaterialStorage::get_singleton()->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
	RD::Uniform u_depth(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ nearest, p_depth }));

	const Vector2 scale = Vector2(p_size) / Vector2(half_of(p_size)) / Vector2(p_buffer_size);
	PushConstant push_constant = {};
	push_constant.scale[0] = scale.x;
	push_constant.scale[1] = scale.y;

	RD *rd = RD::get_singleton();
	rd->draw_list_bind_render_pipeline(p_draw_list, pipelines[mode].get_render_pipeline(RD::INVALID_ID, p_fb_format));
	rd->draw_list_bind_uniform_set(p_draw_list, uniform_set_cache->get_cache(variant, 0, u_depth), 0);
	rd->draw_list_set_push_constant(p_draw_list, &push_constant, sizeof(PushConstant));
	rd->draw_list_draw(p_draw_list, false, 1u, 3u);
}

void HalfSizeBlend::blend(RD::DrawListID p_draw_list, RD::FramebufferFormatID p_fb_format, RID p_half_color, RID p_half_depth, RID p_depth, uint32_t p_view_count, const Size2i &p_size, const Size2i &p_buffer_size, float p_orthographic_scale, bool p_float_color_dither) {
	UniformSetCacheRD *uniform_set_cache = UniformSetCacheRD::get_singleton();
	ERR_FAIL_NULL(uniform_set_cache);
	const int mode = p_view_count > 1 ? MODE_BLEND_MULTIVIEW : MODE_BLEND;
	const RID variant = shader.version_get_shader(shader_version, mode);
	ERR_FAIL_COND(variant.is_null());

	MaterialStorage *material_storage = MaterialStorage::get_singleton();
	const RID nearest = material_storage->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
	const RID linear = material_storage->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
	RD::Uniform u_depth(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ nearest, p_depth }));
	RD::Uniform u_half_depth(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 1, Vector<RID>({ nearest, p_half_depth }));
	RD::Uniform u_half_color(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 2, Vector<RID>({ linear, p_half_color }));

	const Vector2 half_size = half_of(p_size);
	const Vector2 half_buffer = half_of(p_buffer_size);
	PushConstant push_constant = {};
	push_constant.scale[0] = half_size.x / p_size.x;
	push_constant.scale[1] = half_size.y / p_size.y;
	push_constant.half_size[0] = half_size.x;
	push_constant.half_size[1] = half_size.y;
	push_constant.half_pixel[0] = 1.0 / half_buffer.x;
	push_constant.half_pixel[1] = 1.0 / half_buffer.y;
	push_constant.float_color_dither = p_float_color_dither;
	push_constant.orthographic_scale = p_orthographic_scale;

	RD *rd = RD::get_singleton();
	rd->draw_list_bind_render_pipeline(p_draw_list, pipelines[mode].get_render_pipeline(RD::INVALID_ID, p_fb_format));
	rd->draw_list_bind_uniform_set(p_draw_list, uniform_set_cache->get_cache(variant, 0, u_depth, u_half_depth, u_half_color), 0);
	rd->draw_list_set_push_constant(p_draw_list, &push_constant, sizeof(PushConstant));
	rd->draw_list_draw(p_draw_list, false, 1u, 3u);
}
