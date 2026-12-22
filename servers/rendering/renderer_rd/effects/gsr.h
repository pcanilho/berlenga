/**************************************************************************/
/*  gsr.h                                                                 */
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

#include "servers/rendering/renderer_rd/effects/spatial_upscaler.h"
#include "servers/rendering/renderer_rd/pipeline_cache_rd.h"
#include "servers/rendering/renderer_rd/shaders/effects/gsr_upscale.glsl.gen.h"
#include "servers/rendering/renderer_rd/storage_rd/render_scene_buffers_rd.h"

namespace RendererRD {

// Snapdragon Game Super Resolution 1 (Qualcomm, BSD-3-Clause; docs/ideas/mobile-thermal-scaling.md): a spatial
// upscaler and sharpener in one fragment pass, drawn straight into the destination, which suits tile-based GPUs.
// Reads the render size's part of its source under dynamic resolution.
class GSR : public SpatialUpscaler {
public:
	GSR();
	~GSR();

	virtual const Span<char> get_label() const final { return "GSR 1 Upscale"; }
	virtual void ensure_context(Ref<RenderSceneBuffersRD> p_render_buffers) final {}
	virtual void process(Ref<RenderSceneBuffersRD> p_render_buffers, RID p_source_rd_texture, RID p_destination_texture) final;

private:
	enum Variant {
		VARIANT_DEFAULT,
		VARIANT_EDGE_DIRECTION,
		VARIANT_MAX,
	};

	struct PushConstant {
		float texel_size[2];
		float texture_size[2];
		float part_uv[2];
		int32_t part_size[2];
		float edge_threshold;
		float edge_sharpness;
		float max_value;
		float pad;
	};
	static_assert(sizeof(PushConstant) == 48);

	GsrUpscaleShaderRD shader;
	RID shader_version;
	PipelineCacheRD pipelines[VARIANT_MAX];
};

} // namespace RendererRD
