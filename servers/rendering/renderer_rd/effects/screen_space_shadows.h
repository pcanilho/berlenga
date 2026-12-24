/**************************************************************************/
/*  screen_space_shadows.h                                                */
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

#include "core/math/projection.h"
#include "servers/rendering/renderer_rd/shaders/effects/screen_space_shadows.glsl.gen.h"

namespace RendererRD {

// Screen-space sun shadows (Bend Studio, Days Gone; SIGGRAPH 2023, thirdparty/bend_sss): rays marched from each pixel
// towards the sun through the depth pre-pass, 60 pixels long, for the contact detail shadow maps lose (grass, small
// stones, creases). Multiplied into the sun's shadow in the opaque pass. docs/ideas/grass-shadow-lod.md.
class ScreenSpaceShadows {
	struct PushConstant {
		float light_coordinate[4];
		int32_t wave_offset[2];
		int32_t depth_size[2];
		float far_depth;
		float near_depth;
		float surface_thickness;
		float bilinear_threshold;
		float shadow_contrast;
		uint32_t ignore_edge_pixels;
		float orthogonal_depth_scale;
		uint32_t pad;
	};

	ScreenSpaceShadowsShaderRD shader;
	RID shader_version;
	RID pipeline;

public:
	ScreenSpaceShadows();
	~ScreenSpaceShadows();

	// `p_projection`: the camera's clip projection as drawn (depth correction included); `p_to_light_view`: the
	// direction towards the sun in view space.
	void process(RID p_depth, RID p_output, const Size2i &p_size, const Projection &p_projection, const Vector3 &p_to_light_view, float p_surface_thickness, float p_contrast);
};

} // namespace RendererRD
