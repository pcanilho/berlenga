/**************************************************************************/
/*  drawn_bounds.h                                                        */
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

#include "core/math/aabb.h"

// The size of a copy left out of a MultiMesh: too small to draw, but no zero, which a ray tracing instance cannot be.
static constexpr float LEFT_OUT_SCALE = 1e-4f;

// The box of what a MultiMesh buffer of 12 floats a copy draws, outward to whole metres, so that it changes seldom.
// Copies of LEFT_OUT_SCALE do not count; false when there is nothing else. The path tracer leaves out rays to the sun from
// points above every box (rendering/pathtracing/sun_clearance_map): one box without an end would keep them all.
inline bool drawn_bounds(const float *p_buffer, int p_count, const AABB &p_mesh, AABB &r_bounds) {
	const Vector3 half = p_mesh.size * 0.5;
	const Vector3 center = p_mesh.get_center();
	Vector3 low = Vector3(1, 1, 1) * Math::INF;
	Vector3 high = -low;
	for (int i = 0; i < p_count; i++, p_buffer += 12) {
		if (p_buffer[0] == LEFT_OUT_SCALE && p_buffer[5] == LEFT_OUT_SCALE && p_buffer[10] == LEFT_OUT_SCALE) {
			continue;
		}
		for (int row = 0; row < 3; row++) {
			const float *r = p_buffer + row * 4;
			const real_t middle = r[3] + r[0] * center.x + r[1] * center.y + r[2] * center.z;
			const real_t reach = Math::abs(r[0]) * half.x + Math::abs(r[1]) * half.y + Math::abs(r[2]) * half.z;
			low[row] = MIN(low[row], middle - reach);
			high[row] = MAX(high[row], middle + reach);
		}
	}
	if (!(low.x <= high.x)) {
		return false;
	}
	low = low.floor();
	r_bounds = AABB(low, high.ceil() - low);
	return true;
}
