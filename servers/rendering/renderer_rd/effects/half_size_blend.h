/**************************************************************************/
/*  half_size_blend.h                                                     */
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

#pragma once

#include "servers/rendering/renderer_rd/pipeline_cache_rd.h"
#include "servers/rendering/renderer_rd/shaders/effects/half_size_blend.glsl.gen.h"

namespace RendererRD {

// Blended surfaces drawn at half the pixels each way, then laid over the picture (render_mode half_resolution): the
// reduced depth they are tested against, and the depth-aware upscale. docs/ideas/half-resolution-blended.md.
class HalfSizeBlend {
	enum Mode {
		MODE_DEPTH,
		MODE_BLEND,
		MODE_DEPTH_MULTIVIEW,
		MODE_BLEND_MULTIVIEW,
		MODE_MAX
	};

	struct PushConstant {
		float scale[2];
		float half_size[2];
		float half_pixel[2];
		uint32_t float_color_dither;
		float orthographic_scale;
	};

	HalfSizeBlendShaderRD shader;
	RID shader_version;
	PipelineCacheRD pipelines[MODE_MAX];

public:
	static constexpr RD::DataFormat COLOR_FORMAT = RD::DATA_FORMAT_R16G16B16A16_SFLOAT;
	static constexpr uint32_t COLOR_USAGE = RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_COLOR_ATTACHMENT_BIT;
	static constexpr RD::DataFormat DEPTH_FORMAT = RD::DATA_FORMAT_D32_SFLOAT;
	static constexpr uint32_t DEPTH_USAGE = RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;

	// Of a framebuffer of the two.
	static RD::FramebufferFormatID framebuffer_format(uint32_t p_view_count);

	// Odd sizes round up.
	static Size2i half_of(const Size2i &p_size) { return (p_size + Size2i(1, 1)) / 2; }

	// The first draw of the half-size pass: `p_depth`, whose part of `p_size` was drawn, reduced into the depth buffer.
	void draw_depth(RD::DrawListID p_draw_list, RD::FramebufferFormatID p_fb_format, RID p_depth, uint32_t p_view_count, const Size2i &p_size, const Size2i &p_buffer_size);
	// Makes blend()'s pipeline for passes of this format, ahead of the first draw.
	void prepare_blend(RD::FramebufferFormatID p_fb_format, uint32_t p_view_count);
	// `p_orthographic_scale`: 0 in perspective, else what a step of depth is worth as a share of the distance.
	// In the pass of the picture, its viewport and scissor set. `p_depth` as above; the half-size textures hold `p_buffer_size`'s half.
	void blend(RD::DrawListID p_draw_list, RD::FramebufferFormatID p_fb_format, RID p_half_color, RID p_half_depth, RID p_depth, uint32_t p_view_count, const Size2i &p_size, const Size2i &p_buffer_size, float p_orthographic_scale, bool p_float_color_dither);

	HalfSizeBlend();
	~HalfSizeBlend();
};

} // namespace RendererRD
