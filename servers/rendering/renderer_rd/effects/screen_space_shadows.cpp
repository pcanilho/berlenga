/**************************************************************************/
/*  screen_space_shadows.cpp                                              */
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

#include "screen_space_shadows.h"

#include "servers/rendering/renderer_rd/uniform_set_cache_rd.h"

#include "thirdparty/bend_sss/bend_sss_cpu.h"

using namespace RendererRD;

ScreenSpaceShadows::ScreenSpaceShadows() {
	Vector<String> modes;
	modes.push_back("");
	shader.initialize(modes);
	shader_version = shader.version_create();
	pipeline = RD::get_singleton()->compute_pipeline_create(shader.version_get_shader(shader_version, 0));
}

ScreenSpaceShadows::~ScreenSpaceShadows() {
	shader.version_free(shader_version);
}

void ScreenSpaceShadows::process(RID p_depth, RID p_output, const Size2i &p_size, const Projection &p_projection, const Vector3 &p_to_light_view, float p_surface_thickness, float p_contrast) {
	UniformSetCacheRD *uniform_set_cache = UniformSetCacheRD::get_singleton();
	ERR_FAIL_NULL(uniform_set_cache);

	// The sun's point in clip space (w = 0 before projection: a direction). Bend's dispatch builder takes y up
	// (D3D); Vulkan's framebuffer has y down, so y is negated.
	const Vector4 clip = p_projection.xform(Vector4(p_to_light_view.x, p_to_light_view.y, p_to_light_view.z, 0.0));
	float light_projection[4] = { float(clip.x), float(-clip.y), float(clip.z), float(clip.w) };
	float orthogonal_depth_scale = 0.0f;
	if (p_projection.columns[2][3] == 0.0) {
		// An orthographic view: every direction has w = 0 and depth is linear, neither of which Bend's builder and shader
		// take. The sun becomes a point far off along its direction (1e5 pixels: rays parallel to within a pixel over the
		// view, and still room for the depth's slope in 32 bits), and the thickness is measured against the view's height
		// instead of the distance: the height a 75 degree camera sees at distance d is 1.53 d.
		const float pixels = 0.5f * MAX(Math::abs(light_projection[0]) * p_size.x, Math::abs(light_projection[1]) * p_size.y);
		const float w = 1e-3f;
		const float scale = MIN(1e5f * w / MAX(pixels, 1e-9f), 1e5f);
		for (int i = 0; i < 3; i++) {
			light_projection[i] *= scale;
		}
		light_projection[3] = w;
		orthogonal_depth_scale = Math::abs(p_projection.columns[2][2]) * 2.0 / MAX(Math::abs(p_projection.columns[1][1]), CMP_EPSILON) / 1.53;
	}
	int viewport[2] = { p_size.x, p_size.y };
	int min_bounds[2] = { 0, 0 };
	int max_bounds[2] = { p_size.x, p_size.y };
	const Bend::DispatchList list = Bend::BuildDispatchList(light_projection, viewport, min_bounds, max_bounds, false, 64);

	PushConstant push_constant = {};
	for (int i = 0; i < 4; i++) {
		push_constant.light_coordinate[i] = list.LightCoordinate_Shader[i];
	}
	push_constant.depth_size[0] = p_size.x;
	push_constant.depth_size[1] = p_size.y;
	push_constant.far_depth = 0.0; // reverse Z
	push_constant.near_depth = 1.0;
	// One pixel, unless set: a pixel's width as a share of its distance (of the view's height / 1.53 in an orthographic
	// one). A caster is known to be as deep as it is seen wide, and no more: a grass blade taken for a slab half a percent
	// of the distance deep shades all the ground between it and its real shadow.
	const float pixel = orthogonal_depth_scale > 0.0f ? 1.53f / p_size.y : float(2.0 / (MAX(Math::abs(p_projection.columns[1][1]), CMP_EPSILON) * p_size.y));
	push_constant.surface_thickness = p_surface_thickness > 0.0f ? p_surface_thickness : pixel;
	push_constant.bilinear_threshold = 0.02;
	push_constant.shadow_contrast = p_contrast;
	push_constant.orthogonal_depth_scale = orthogonal_depth_scale;
	// Bend's IgnoreEdgePixels, which its notes advise for scenes with many large flat surfaces: on flat ground far
	// away at a grazing view, neighbouring depths differ by more than the 2% bilinear threshold, so the pixels there are
	// taken for edges and shade the ground they belong to (thin dark lines along the depth bands; also dark dots on lit
	// silhouettes). An edge pixel then casts no shadow itself; the caster's other pixels still do.
	push_constant.ignore_edge_pixels = 1;

	RID sss_shader = shader.version_get_shader(shader_version, 0);
	RD::Uniform u_depth(RD::UNIFORM_TYPE_TEXTURE, 0, Vector<RID>({ p_depth }));
	RD::Uniform u_output(RD::UNIFORM_TYPE_IMAGE, 1, Vector<RID>({ p_output }));

	RD::ComputeListID compute_list = RD::get_singleton()->compute_list_begin();
	RD::get_singleton()->compute_list_bind_compute_pipeline(compute_list, pipeline);
	RD::get_singleton()->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(sss_shader, 0, u_depth, u_output), 0);
	for (int i = 0; i < list.DispatchCount; i++) {
		const Bend::DispatchData &d = list.Dispatch[i];
		push_constant.wave_offset[0] = d.WaveOffset_Shader[0];
		push_constant.wave_offset[1] = d.WaveOffset_Shader[1];
		RD::get_singleton()->compute_list_set_push_constant(compute_list, &push_constant, sizeof(PushConstant));
		RD::get_singleton()->compute_list_dispatch(compute_list, d.WaveCount[0], d.WaveCount[1], d.WaveCount[2]);
	}
	RD::get_singleton()->compute_list_end();
}
