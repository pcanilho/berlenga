/**************************************************************************/
/*  test_bend_map.h                                                       */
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

#include "../vegetation_motion_bound.h"

#include "tests/test_macros.h"

namespace TestBendMap {

static constexpr int RES = 16;
static constexpr float TEXEL = 0.25f;

// A map at p_origin with one press at the world texel p_at.
static LocalVector<Vector2> press_at(Vector2i p_origin, Vector2i p_at) {
	LocalVector<Vector2> map;
	map.resize(RES * RES);
	for (Vector2 &b : map) {
		b = Vector2();
	}
	const Vector2i t = p_at - p_origin;
	if (t.x >= 0 && t.y >= 0 && t.x < RES && t.y < RES) {
		map[t.y * RES + t.x] = Vector2(0.5f, 0.25f);
	}
	return map;
}

TEST_CASE("[Vegetation] A bend map that follows the camera changes only where a press changes") {
	using namespace VegetationMotionBound;
	const Vector2i nowhere(1000, 1000);
	LocalVector<Vector2> sent;
	Vector2i sent_origin;
	Rect2 dirty;

	CHECK_MESSAGE(bend_map_changed(press_at(Vector2i(), nowhere), Vector2i(), RES, TEXEL, sent, sent_origin, dirty), "The first map is new.");
	CHECK(dirty == Rect2(0, 0, RES * TEXEL, RES * TEXEL));
	CHECK_FALSE_MESSAGE(bend_map_changed(press_at(Vector2i(1, 0), nowhere), Vector2i(1, 0), RES, TEXEL, sent, sent_origin, dirty), "An empty map moved.");
	CHECK(sent_origin == Vector2i(1, 0));

	const Vector2i foot(8, 6);
	CHECK_MESSAGE(bend_map_changed(press_at(Vector2i(1, 0), foot), Vector2i(1, 0), RES, TEXEL, sent, sent_origin, dirty), "A foot came down.");
	CHECK(dirty == Rect2(foot.x * TEXEL, foot.y * TEXEL, TEXEL, TEXEL));
	CHECK_FALSE_MESSAGE(bend_map_changed(press_at(Vector2i(3, 2), foot), Vector2i(3, 2), RES, TEXEL, sent, sent_origin, dirty), "The map moved over a standing print.");
	CHECK_FALSE_MESSAGE(bend_map_changed(press_at(Vector2i(3, 2), foot), Vector2i(3, 2), RES, TEXEL, sent, sent_origin, dirty), "Nothing moved.");

	CHECK_MESSAGE(bend_map_changed(press_at(Vector2i(20, 2), foot), Vector2i(20, 2), RES, TEXEL, sent, sent_origin, dirty), "The map left the print behind.");
	CHECK(dirty.has_point((Vector2(foot) + Vector2(0.5f, 0.5f)) * TEXEL));
	CHECK_FALSE(bend_map_pressed(sent));
}

TEST_CASE("[Vegetation] A print on the edge of a bend map that moves redraws both rects") {
	using namespace VegetationMotionBound;
	LocalVector<Vector2> sent;
	Vector2i sent_origin;
	Rect2 dirty;
	const Vector2i foot(0, 5);
	bend_map_changed(press_at(Vector2i(), foot), Vector2i(), RES, TEXEL, sent, sent_origin, dirty);
	CHECK(bend_map_changed(press_at(Vector2i(-1, 0), foot), Vector2i(-1, 0), RES, TEXEL, sent, sent_origin, dirty));
	CHECK(dirty == Rect2(-TEXEL, 0, (RES + 1) * TEXEL, RES * TEXEL));
}

// What a plant's shader reads at a point: the texels filtered and repeated, zero off the map and outside the rect that
// holds a press.
static Vector2 read_map(const LocalVector<Vector2> &p_map, Vector2i p_origin, const Vector2 &p_at) {
	const Vector4 live = VegetationMotionBound::bend_map_live_rect(p_map, p_origin, RES, TEXEL);
	if (p_at.x < live.x || p_at.y < live.y || p_at.x > live.x + live.z || p_at.y > live.y + live.w) {
		return Vector2();
	}
	const Vector2 uv = p_at / (TEXEL * RES) - Vector2(p_origin) / RES;
	if (uv.x <= 0.0f || uv.y <= 0.0f || uv.x >= 1.0f || uv.y >= 1.0f) {
		return Vector2();
	}
	const Vector2 t = p_at / TEXEL - Vector2(p_origin) - Vector2(0.5f, 0.5f);
	const Vector2 f = t - t.floor();
	const auto texel = [&](int p_x, int p_z) {
		return p_map[Math::posmod(int(Math::floor(t.y)) + p_z, RES) * RES + Math::posmod(int(Math::floor(t.x)) + p_x, RES)];
	};
	return texel(0, 0).lerp(texel(1, 0), f.x).lerp(texel(0, 1).lerp(texel(1, 1), f.x), f.y);
}

TEST_CASE("[Vegetation] Every point where a bend map reads otherwise lies on a marked square") {
	using namespace VegetationMotionBound;
	uint32_t seed = 7;
	const auto pick = [&](int p_n) {
		seed = hash_murmur3_one_32(seed);
		return int(seed % uint32_t(p_n));
	};
	LocalVector<Vector2> sent;
	Vector2i sent_origin;
	LocalVector<Vector2> now;
	now.resize(RES * RES);
	for (Vector2 &b : now) {
		b = Vector2();
	}
	Vector2i origin;
	Rect2 dirty;
	BendMapMarks marks;
	bend_map_changed(now, origin, RES, TEXEL, sent, sent_origin, dirty, &marks);
	int differ = 0, missed = 0, marked = 0, points = 0;
	for (int step = 0; step < 300; step++) {
		LocalVector<Vector2> before;
		before = now;
		const Vector2i before_origin = origin;
		if (step % 3) {
			origin += Vector2i(pick(5) - 2, pick(5) - 2);
			const Vector2i shift = origin - before_origin;
			for (int z = 0; z < RES; z++) {
				for (int x = 0; x < RES; x++) {
					const int sx = x + shift.x, sz = z + shift.y;
					now[z * RES + x] = sx >= 0 && sz >= 0 && sx < RES && sz < RES ? before[sz * RES + sx] : Vector2();
				}
			}
		}
		for (int i = pick(3); i > 0; i--) {
			now[pick(RES * RES)] = pick(3) ? Vector2() : Vector2(0.25f * (1 + pick(3)), 0.5f);
		}
		if (step % 40 == 39) {
			for (Vector2 &b : now) {
				b = Vector2();
			}
		}
		const bool changed = bend_map_changed(now, origin, RES, TEXEL, sent, sent_origin, dirty, &marks);
		for (int i = 0; i < 1500; i++) {
			const Vector2 at = (Vector2(origin) + Vector2(pick(1000), pick(1000)) * (0.001f * (RES + 8)) - Vector2(4, 4)) * TEXEL;
			const bool on = changed && marks.meets(Rect2(at, Vector2()));
			const bool other = !read_map(now, origin, at).is_equal_approx(read_map(before, before_origin, at));
			points++;
			marked += on;
			differ += other;
			missed += other && !on;
		}
	}
	CHECK(missed == 0);
	CHECK(differ > 1000);
	CHECK_MESSAGE(marked < points * 2 / 3, "The marks stay well under the whole map.");
}

} // namespace TestBendMap
