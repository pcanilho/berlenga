/**************************************************************************/
/*  water_fft_rows.h                                                      */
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

#include "core/string/ustring.h"
#include "core/templates/rid.h"

class RenderingDevice;

// The shared memory FFT of water_fft_rows.glsl, built for one grid size: the sea's cascades, the surface waves and the
// wake each hold one. Render thread only.
class WaterFFTRows {
	RID shader;
	RID pipeline;
	int n = 0;

public:
	static constexpr int MIN_N = 8;
	static constexpr int MAX_N = 1024; // a group's shared memory; larger grids take the per-stage passes

	static bool fits(int p_n) { return p_n >= MIN_N && p_n <= MAX_N && (p_n & (p_n - 1)) == 0; }

	// Builds the pipeline for p_n x p_n grids, or keeps the one it has. Free the uniform sets of the old size first.
	bool build(RenderingDevice *p_rd, int p_n, const String &p_name);
	void free(RenderingDevice *p_rd);

	bool is_valid() const { return pipeline.is_valid(); }
	RID get_shader() const { return shader; }
	RID get_pipeline() const { return pipeline; }

	// Work groups along y for a whole grid: a group transforms as many lines as fit 1024 points.
	uint32_t groups() const { return (uint32_t)MAX(1, n / MAX(1, MAX_N / MAX(1, n))); }
};
