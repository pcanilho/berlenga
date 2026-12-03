/**************************************************************************/
/*  terrain_height_import.h                                               */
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
#include "core/templates/local_vector.h"

// A heightmap from an outside terrain tool (Gaea, World Machine, Houdini, ...) read at full precision.
// 16-bit PNG (grey, grey+alpha, RGB or RGBA: the first channel), 8-bit PNG and other images Godot loads, EXR, and raw
// files: .r16 (unsigned 16-bit little-endian) and .r32 (32-bit float little-endian), square (World Machine's and
// Gaea's raw exports). Integer formats come out as 0..1; float formats (EXR, .r32) as stored.
namespace TerrainHeightImport {

struct Grid {
	int width = 0;
	int height = 0;
	bool normalised = true; // false: float data as stored (EXR, .r32)
	LocalVector<float> values; // row-major, top row first (z grows downwards in the image)
};

bool load(const String &p_path, Grid &r_grid, String &r_error);

// Bilinear sample at u, v in 0..1 (pixel centres at the edges: 0 is the first pixel, 1 the last).
float sample(const Grid &p_grid, double p_u, double p_v);

} // namespace TerrainHeightImport
