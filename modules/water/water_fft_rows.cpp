/**************************************************************************/
/*  water_fft_rows.cpp                                                    */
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

#include "water_fft_rows.h"

#include "water_fft_rows.glsl.gen.h"

#include "core/math/math_funcs.h"
#include "servers/rendering/rendering_device_binds.h"

bool WaterFFTRows::build(RenderingDevice *p_rd, int p_n, const String &p_name) {
	if (n == p_n && is_valid()) {
		return true;
	}
	free(p_rd);
	ERR_FAIL_COND_V(!fits(p_n), false);
	// The size is written into the text, so every stage's strides and the group's size are constants.
	const String size_line = "#define LOG2N 8\n";
	const String text = String(water_fft_rows_shader_glsl);
	ERR_FAIL_COND_V(!text.contains(size_line), false);
	Ref<RDShaderFile> file;
	file.instantiate();
	if (file->parse_versions_from_text(text.replace(size_line, vformat("#define LOG2N %d\n", Math::get_shift_from_power_of_2((uint32_t)p_n)))) != OK) {
		ERR_PRINT("Water: the shared memory FFT's shader failed to compile.");
		return false;
	}
	shader = p_rd->shader_create_from_spirv(file->get_spirv_stages());
	ERR_FAIL_COND_V(shader.is_null(), false);
	p_rd->set_resource_name(shader, p_name);
	pipeline = p_rd->compute_pipeline_create(shader);
	ERR_FAIL_COND_V(pipeline.is_null(), false);
	p_rd->set_resource_name(pipeline, p_name);
	n = p_n;
	return true;
}

void WaterFFTRows::free(RenderingDevice *p_rd) {
	for (RID *r : { &pipeline, &shader }) {
		if (r->is_valid()) {
			p_rd->free_rid(*r);
			*r = RID();
		}
	}
	n = 0;
}
