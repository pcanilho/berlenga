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

} // namespace TestBendMap
