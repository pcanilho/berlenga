/**************************************************************************/
/*  frame_generation_ui.cpp                                               */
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

#include "frame_generation_ui.h"

#include "servers/rendering/renderer_rd/uniform_set_cache_rd.h"

using namespace RendererRD;

FrameGenerationUI::FrameGenerationUI() {
	Vector<String> modes;
	modes.push_back("\n#define MODE_CAPTURE\n");
	modes.push_back("\n#define MODE_EXTRACT\n");
	modes.push_back("\n#define MODE_CAPTURE\n#define OUTPUT_PQ\n");
	modes.push_back("\n#define MODE_EXTRACT\n#define OUTPUT_PQ\n");
	shader.initialize(modes);
	shader_version = shader.version_create();
	for (int i = 0; i < MODE_MAX; i++) {
		pipelines[i] = RD::get_singleton()->compute_pipeline_create(shader.version_get_shader(shader_version, i));
	}
}

FrameGenerationUI::~FrameGenerationUI() {
	shader.version_free(shader_version);
}

void FrameGenerationUI::_dispatch(Mode p_mode, RID p_frame, RID p_second, RID p_ui, RID p_hudless_pq, const Size2i &p_size, float p_output_max_value, float p_reference_multiplier) {
	UniformSetCacheRD *uniform_set_cache = UniformSetCacheRD::get_singleton();
	ERR_FAIL_NULL(uniform_set_cache);

	PushConstant push_constant = {};
	push_constant.size[0] = p_size.x;
	push_constant.size[1] = p_size.y;
	push_constant.output_max_value = p_output_max_value;
	push_constant.reference_multiplier = p_reference_multiplier;

	const bool extract = p_mode == MODE_EXTRACT || p_mode == MODE_EXTRACT_PQ;
	RID mode_shader = shader.version_get_shader(shader_version, p_mode);
	RD::Uniform u_frame(RD::UNIFORM_TYPE_IMAGE, 0, Vector<RID>({ p_frame }));
	RD::Uniform u_second(RD::UNIFORM_TYPE_IMAGE, 0, Vector<RID>({ p_second }));

	if (extract) {
		RD::get_singleton()->draw_command_begin_label("Frame Generation UI Extract");
	} else {
		RD::get_singleton()->draw_command_begin_label("Frame Generation HUD-less Capture");
	}
	RD::ComputeListID compute_list = RD::get_singleton()->compute_list_begin();
	RD::get_singleton()->compute_list_bind_compute_pipeline(compute_list, pipelines[p_mode]);
	RD::get_singleton()->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(mode_shader, 0, u_frame), 0);
	RD::get_singleton()->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(mode_shader, 1, u_second), 1);
	if (extract) {
		RD::Uniform u_ui(RD::UNIFORM_TYPE_IMAGE, 0, Vector<RID>({ p_ui }));
		RD::get_singleton()->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(mode_shader, 2, u_ui), 2);
	}
	if (p_mode == MODE_EXTRACT_PQ) {
		RD::Uniform u_hudless(RD::UNIFORM_TYPE_IMAGE, 0, Vector<RID>({ p_hudless_pq }));
		RD::get_singleton()->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(mode_shader, 3, u_hudless), 3);
	}
	RD::get_singleton()->compute_list_set_push_constant(compute_list, &push_constant, sizeof(PushConstant));
	RD::get_singleton()->compute_list_dispatch_threads(compute_list, p_size.x, p_size.y, 1);
	RD::get_singleton()->compute_list_end();
	RD::get_singleton()->draw_command_end_label();
}

void FrameGenerationUI::capture_hudless(RID p_frame, RID p_hudless, const Size2i &p_size) {
	_dispatch(MODE_CAPTURE, p_frame, p_hudless, RID(), RID(), p_size, 1.0f, 1.0f);
}

void FrameGenerationUI::extract_ui(RID p_frame, RID p_hudless, RID p_ui, const Size2i &p_size) {
	_dispatch(MODE_EXTRACT, p_frame, p_hudless, p_ui, RID(), p_size, 1.0f, 1.0f);
}

void FrameGenerationUI::capture_scene_pq(RID p_frame, RID p_scene, const Size2i &p_size) {
	_dispatch(MODE_CAPTURE_PQ, p_frame, p_scene, RID(), RID(), p_size, 1.0f, 1.0f);
}

void FrameGenerationUI::extract_ui_pq(RID p_frame, RID p_scene, RID p_hudless, RID p_ui, const Size2i &p_size, float p_output_max_value, float p_reference_multiplier) {
	_dispatch(MODE_EXTRACT_PQ, p_frame, p_scene, p_ui, p_hudless, p_size, p_output_max_value, p_reference_multiplier);
}
