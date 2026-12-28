/**************************************************************************/
/*  render_raytracing_sun_clearance.h                                     */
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
#include "core/math/vector2.h"
#include "core/templates/local_vector.h"
#include "core/templates/span.h"

// Where a point needs no shadow ray towards the sun: a height map laid out along the sun's direction, of the highest
// thing that can shade each cell. A point p slides along the light to height 0 at p.xz - p.y * slope, so everything on
// its way to the sun lies under the same cell, and above the cell's height nothing is left to meet. It is one
// level of a min-max shadow map (Chen, Baran, Durand and Jarosz, "Real-Time Volumetric Shadows using 1D Min-Max
// Mipmaps", 2011: what lies on the light's side of a cell's nearest occluder is lit without a test), made from the
// instances' boxes instead of a drawn map: a "no" costs one texel, a "maybe" its ray as before. The answer is exact: every box
// is grown by the sun's own width and by MARGIN. docs/ideas/pt-light-ray-cost.md.
struct RTSunClearance {
	static constexpr int SIZE = 128; // Cells a side.
	static constexpr float MARGIN = 2.0f; // Metres round and above every box, for what moves past its box in the wind.

	LocalVector<float> heights; // SIZE * SIZE, rows along z, relative to the origin like everything here.
	Vector2 slope; // The direction towards the sun, x and z over y.
	Vector2 corner; // Of the first cell.
	float cell = 0.0f; // Metres.
	float top = 0.0f; // Of the whole scene.

	// From the casters' world boxes (those without a volume cast nothing), for points within p_reach of p_eye. p_sun points
	// towards the light, p_sun_radius is half its angular width. False when every ray must be traced: no sun, a sun at the
	// horizon or a caster without bounds. r_changed: the heights differ from the last build's.
	bool build(Span<AABB> p_casters, const Vector3 &p_origin, const Vector3 &p_eye, const Vector3 &p_sun, float p_sun_radius, float p_reach, bool &r_changed) {
		r_changed = false;
		const float elevation = Math::asin(CLAMP(float(p_sun.y), -1.0f, 1.0f));
		const float lowest = elevation - p_sun_radius; // Of the rays towards the sun's disc.
		if (p_sun.is_zero_approx() || lowest < 0.02f || !(p_reach > 0.0f)) {
			return false;
		}
		float floor_height = Math::INF;
		top = -Math::INF;
		boxes.clear();
		AABB last;
		for (const AABB &box : p_casters) {
			// Nine in ten of a meadow's instances share the box of the one before: a tuft's kinds, a tree's levels.
			if (box.position == last.position && box.size == last.size) {
				continue;
			}
			last = box;
			if (box.size == Vector3()) {
				continue;
			}
			if (!box.is_finite()) {
				return false;
			}
			// Grown on every side before it slides along the light: what stands above the box shades further out than it.
			const AABB grown = box.grow(MARGIN);
			floor_height = MIN(floor_height, float(grown.position.y - p_origin.y));
			top = MAX(top, float(grown.position.y + grown.size.y - p_origin.y));
			boxes.push_back(grown);
		}
		if (top < floor_height) {
			floor_height = 0.0f; // Nothing casts a shadow.
			top = 0.0f;
		}
		slope = Vector2(p_sun.x, p_sun.z) / p_sun.y;
		// Points up to p_reach high slide up to p_reach * slope away from the sun's side: the map is centred half way there.
		const float slant = MIN(slope.length(), real_t(2.0));
		cell = 2.0f * p_reach * (1.0f + 0.5f * slant) / float(SIZE);
		const Vector3 eye = p_eye - p_origin;
		const Vector2 middle = Vector2(eye.x, eye.z) - slope * (eye.y + 0.5f * p_reach * slant / MAX(slope.length(), real_t(1e-6)));
		corner = (middle / cell).floor() * cell - Vector2(cell, cell) * (SIZE / 2); // Whole cells: a still scene's map stays the same.
		// A ray towards the disc's lowest edge drifts this far from the middle's for each metre it climbs.
		const float spread = Math::sin(p_sun_radius) / (Math::sin(elevation) * Math::sin(lowest));

		scratch.resize(SIZE * SIZE);
		for (float &height : scratch) {
			height = floor_height;
		}
		for (const AABB &box : boxes) {
			const Vector3 from = box.position - p_origin;
			const float bottom = float(from.y);
			const float highest = bottom + float(box.size.y);
			const float grow = (highest - floor_height) * spread;
			int begin[2];
			int end[2];
			for (int i = 0; i < 2; i++) {
				const int axis = i * 2;
				const float low = float(slope[i]) * bottom;
				const float high = float(slope[i]) * highest;
				begin[i] = MAX(_cell(float(from[axis]) - MAX(low, high) - grow, i), 0);
				end[i] = MIN(_cell(float(from[axis] + box.size[axis]) - MIN(low, high) + grow, i), SIZE - 1);
			}
			for (int z = begin[1]; z <= end[1]; z++) {
				float *row = scratch.ptr() + z * SIZE;
				for (int x = begin[0]; x <= end[0]; x++) {
					row[x] = MAX(row[x], highest);
				}
			}
		}
		r_changed = heights.size() != scratch.size() || memcmp(heights.ptr(), scratch.ptr(), scratch.size() * sizeof(float)) != 0;
		if (r_changed) {
			SWAP(heights, scratch);
		}
		return true;
	}

	// How much of the columns of air over the cells, from p_eye_height up to p_reach over it, the map calls clear.
	float open_share(float p_eye_height, float p_reach) const {
		double open = 0.0;
		for (const float height : heights) {
			open += CLAMP(1.0f - (height - p_eye_height) / p_reach, 0.0f, 1.0f);
		}
		return float(open / double(SIZE * SIZE));
	}

	// As rt_sun_is_clear() (scene_raytracing_raygen.glsl) tells it, for a point relative to the origin.
	bool is_clear(const Vector3 &p_point) const {
		const int x = _cell(float(p_point.x - p_point.y * slope.x), 0);
		const int z = _cell(float(p_point.z - p_point.y * slope.y), 1);
		const bool inside = x >= 0 && x < SIZE && z >= 0 && z < SIZE;
		return p_point.y > (inside ? heights[z * SIZE + x] : top);
	}

private:
	LocalVector<float> scratch;
	LocalVector<AABB> boxes;

	int _cell(float p_place, int p_axis) const {
		const float place = (p_place - float(corner[p_axis])) / cell;
		return int(CLAMP(place, -1.0f, float(SIZE)) + 1.0f) - 1; // Rounds down, as nothing here is negative.
	}
};
