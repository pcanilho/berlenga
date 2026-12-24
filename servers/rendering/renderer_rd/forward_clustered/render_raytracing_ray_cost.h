/**************************************************************************/
/*  render_raytracing_ray_cost.h                                          */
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

#include "servers/rendering/renderer_rd/shaders/raytracing/raytracing_ray_cost.glsl.gen.h"

class RenderDataRD;

namespace RendererSceneRenderImplementation {

struct RTViewportState;

// BERLENGA_PT_RAY_COST=1 (environment, read at startup): after each path traced frame, traces the frame's sets of rays
// again from a compute shader that does next to nothing else, one timestamp a set ("PT Ray Cost ..."), so a GPU profile
// tells what the acceleration structures cost from what the path tracer's shaders cost. =2 also counts the triangles a
// ray meets on its whole way (slow). Every 60 frames a PT_RAY_COST line says how many rays hit, and how near.
// docs/ideas/pt-ray-cost.md.
class RTRayCost {
public:
	static int wanted();

	// p_traced: the picture the frame's trace wrote.
	void dispatch(RTViewportState *p_state, const RenderDataRD *p_render_data, const Size2i &p_size, RID p_traced);

	~RTRayCost();

private:
	static constexpr uint32_t RAY_SETS = 6;
	static constexpr uint32_t RAY_KINDS = 4;
	static constexpr uint32_t STATS_STRIDE = 8;

	// raytracing_ray_cost.glsl, Params.
	struct PushConstant {
		float origin[4];
		float corner[4];
		float step_x[4];
		float step_y[4];
		float sun[4];
		uint32_t size[2];
		uint32_t rays;
		uint32_t frame;
		uint32_t mask_camera;
		uint32_t mask_bounce;
		uint32_t mask_shadow;
		uint32_t count;
	};
	static_assert(sizeof(PushConstant) <= 128, "RTRayCost's push constant must fit the 128 bytes every device has.");

	static void _on_stats_read(const PackedByteArray &p_data);

	RaytracingRayCostShaderRD shader;
	RID version;
	RID version_shader;
	RID pipeline;
	RID stats_buffer;
	bool failed = false;
	uint32_t frames = 0;
};

} // namespace RendererSceneRenderImplementation
