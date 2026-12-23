/**************************************************************************/
/*  gsr.cpp                                                               */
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

#include "gsr.h"

#include "core/config/project_settings.h"
#include "servers/rendering/renderer_rd/framebuffer_cache_rd.h"
#include "servers/rendering/renderer_rd/storage_rd/material_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/texture_storage.h"
#include "servers/rendering/renderer_rd/uniform_set_cache_rd.h"

using namespace RendererRD;

GSR::GSR() {
	Vector<String> modes;
	modes.push_back("\n");
	modes.push_back("\n#define USE_EDGE_DIRECTION\n");
	shader.initialize(modes);
	shader_version = shader.version_create();
	for (int i = 0; i < VARIANT_MAX; i++) {
		pipelines[i].setup(shader.version_get_shader(shader_version, i), RD::RENDER_PRIMITIVE_TRIANGLES, RD::PipelineRasterizationState(), RD::PipelineMultisampleState(), RD::PipelineDepthStencilState(), RD::PipelineColorBlendState::create_disabled(), 0);
	}
}

GSR::~GSR() {
	for (int i = 0; i < VARIANT_MAX; i++) {
		pipelines[i].clear();
	}
	shader.version_free(shader_version);
}

void GSR::process(Ref<RenderSceneBuffersRD> p_render_buffers, RID p_source_rd_texture, RID p_destination_texture) {
	UniformSetCacheRD *uniform_set_cache = UniformSetCacheRD::get_singleton();
	ERR_FAIL_NULL(uniform_set_cache);
	MaterialStorage *material_storage = MaterialStorage::get_singleton();
	ERR_FAIL_NULL(material_storage);
	TextureStorage *texture_storage = TextureStorage::get_singleton();
	ERR_FAIL_NULL(texture_storage);

	const Size2i internal_size = p_render_buffers->get_internal_size();
	// Dynamic resolution: the part drawn this frame (the whole internal size otherwise).
	Size2i part = p_render_buffers->get_render_size();
	if (part.x <= 0 || part.y <= 0 || part.x > internal_size.x || part.y > internal_size.y || p_render_buffers->get_view_count() != 1) {
		part = internal_size;
	}

	PushConstant push_constant;
	push_constant.texel_size[0] = 1.0f / float(internal_size.x);
	push_constant.texel_size[1] = 1.0f / float(internal_size.y);
	push_constant.texture_size[0] = float(internal_size.x);
	push_constant.texture_size[1] = float(internal_size.y);
	push_constant.part_uv[0] = float(part.x) / float(internal_size.x);
	push_constant.part_uv[1] = float(part.y) / float(internal_size.y);
	push_constant.part_size[0] = part.x;
	push_constant.part_size[1] = part.y;
	// Qualcomm's values for phones: edge threshold 8/255 (4/255 for VR), sharpness 2 (any of 1-2).
	push_constant.edge_threshold = GLOBAL_GET_CACHED(float, "rendering/scaling_3d/gsr_edge_threshold") / 255.0f;
	push_constant.edge_sharpness = GLOBAL_GET_CACHED(float, "rendering/scaling_3d/gsr_edge_sharpness");
	// Tonemapped SDR is 0-1; HDR 2D keeps values above 1.
	push_constant.max_value = texture_storage->render_target_is_using_hdr(p_render_buffers->get_render_target()) ? 65504.0f : 1.0f;
	push_constant.pad = 0.0f;

	const int variant = GLOBAL_GET_CACHED(bool, "rendering/scaling_3d/gsr_edge_direction") ? VARIANT_EDGE_DIRECTION : VARIANT_DEFAULT;
	RID shader_rid = shader.version_get_shader(shader_version, variant);
	ERR_FAIL_COND(shader_rid.is_null());

	RID default_sampler = material_storage->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
	RD::Uniform u_source(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, { default_sampler, p_source_rd_texture });

	RID dest_fb = FramebufferCacheRD::get_singleton()->get_cache(p_destination_texture);
	RD::DrawListID draw_list = RD::get_singleton()->draw_list_begin(dest_fb, RD::DRAW_IGNORE_COLOR_0);
	RD::get_singleton()->draw_list_bind_render_pipeline(draw_list, pipelines[variant].get_render_pipeline(RD::INVALID_ID, RD::get_singleton()->framebuffer_get_format(dest_fb), false, RD::get_singleton()->draw_list_get_current_pass()));
	RD::get_singleton()->draw_list_bind_uniform_set(draw_list, uniform_set_cache->get_cache(shader_rid, 0, u_source), 0);
	RD::get_singleton()->draw_list_set_push_constant(draw_list, &push_constant, sizeof(PushConstant));
	RD::get_singleton()->draw_list_draw(draw_list, false, 1u, 3u);
	RD::get_singleton()->draw_list_end();
}
