/**************************************************************************/
/*  gsr2.h                                                                */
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
#include "servers/rendering/renderer_rd/shaders/effects/gsr2_convert.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/effects/gsr2_upscale.glsl.gen.h"
#include "servers/rendering/renderer_rd/storage_rd/render_scene_buffers_rd.h"

namespace RendererRD {

// Snapdragon Game Super Resolution 2 (Qualcomm, BSD-3-Clause; docs/ideas/mobile-temporal-upscaling.md), the two-pass
// fragment version: a temporal upscaler in two draws over the screen, which suits tile-based GPUs. One view.
class GSR2 {
public:
	GSR2();
	~GSR2();

	// Of this frame and the last, without jitter.
	struct Cameras {
		Projection projection;
		Transform3D transform;
		Projection prev_projection;
		Transform3D prev_transform;

		bool same() const { return projection == prev_projection && transform == prev_transform; }
	};

	struct Params {
		RID color;
		RID motion_edge; // As convert() left it.
		RID history; // The last output; not read with `reset`.
		RID last_motion_edge; // The last frame's, where something moved by itself in it; else null.
		Vector2 last_part; // The part of it that was drawn, in UV.
		RID output;
		Vector2 jitter; // In pixels of the part drawn.
		bool still = false; // The camera has rested for some frames.
		bool reset = false;
		bool alpha = false; // Keep the image's alpha (transparent viewports).
	};

	// Where each pixel was in the last frame minus where it is, in UV of the view, for upscalers that take only that.
	// `p_object_motion`: the same for what moved by itself, -1 elsewhere; may be null.
	void motion(Ref<RenderSceneBuffersRD> p_render_buffers, const Cameras &p_cameras, RID p_object_motion, RID p_destination);
	// The first pass.
	void convert(Ref<RenderSceneBuffersRD> p_render_buffers, const Cameras &p_cameras, RID p_object_motion, RID p_destination);
	// The second pass, from the drawn part of the color to the whole output.
	void upscale(Ref<RenderSceneBuffersRD> p_render_buffers, const Params &p_params);

private:
	enum ConvertVariant {
		CONVERT_VARIANT_MOTION,
		CONVERT_VARIANT_MOTION_OBJECTS,
		CONVERT_VARIANT_CONVERT,
		CONVERT_VARIANT_CONVERT_OBJECTS,
		CONVERT_VARIANT_MAX,
	};

	enum UpscaleVariant {
		UPSCALE_VARIANT_COLOR,
		UPSCALE_VARIANT_ALPHA,
		UPSCALE_VARIANT_MAX,
	};

	enum Dither {
		DITHER_NONE,
		DITHER_FLOAT_11_11_10,
		DITHER_UNORM_10,
	};

	struct ConvertPushConstant {
		float reprojection[16];
		float texel_size[2];
		float part_texel_size[2];
		int32_t part_max[2];
		float depth_separation;
		uint32_t same_camera;
	};
	static_assert(sizeof(ConvertPushConstant) == 96);

	struct UpscalePushConstant {
		float part_size[2];
		float part_texel_size[2];
		float jitter[2];
		float output_size[2];
		float scale;
		float box_scale;
		float still_contribution;
		uint32_t reset;
		int32_t dither;
		float noise_offset;
		float last_part[2];
	};
	static_assert(sizeof(UpscalePushConstant) == 64);

	Gsr2ConvertShaderRD convert_shader;
	RID convert_shader_version;
	PipelineCacheRD convert_pipelines[CONVERT_VARIANT_MAX];

	Gsr2UpscaleShaderRD upscale_shader;
	RID upscale_shader_version;
	PipelineCacheRD upscale_pipelines[UPSCALE_VARIANT_MAX];

	void _convert(Ref<RenderSceneBuffersRD> p_render_buffers, const Cameras &p_cameras, RID p_object_motion, RID p_destination, ConvertVariant p_variant);
};

} // namespace RendererRD
