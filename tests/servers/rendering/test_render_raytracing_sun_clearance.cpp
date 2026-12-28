/**************************************************************************/
/*  test_render_raytracing_sun_clearance.cpp                              */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_render_raytracing_sun_clearance)

#include "core/math/random_pcg.h"
#include "servers/rendering/renderer_rd/forward_clustered/render_raytracing_sun_clearance.h"

namespace TestRenderRaytracingSunClearance {

// A valley's worth of boxes: hills, trees and a few things in the air.
static LocalVector<AABB> _scene(RandomPCG &r_random) {
	LocalVector<AABB> boxes;
	for (int i = 0; i < 60; i++) {
		const Vector3 size(r_random.randf() * 200 + 20, r_random.randf() * 150, r_random.randf() * 200 + 20);
		boxes.push_back(AABB(Vector3(r_random.randf() * 2400 - 1200, -30, r_random.randf() * 2400 - 1200), size));
	}
	for (int i = 0; i < 300; i++) {
		boxes.push_back(AABB(Vector3(r_random.randf() * 1000 - 500, r_random.randf() * 100, r_random.randf() * 1000 - 500), Vector3(4, r_random.randf() * 20, 4)));
	}
	boxes.push_back(AABB()); // Casts nothing.
	return boxes;
}

TEST_CASE("[RenderRaytracing] The sun clearance map never clears a point that something shades") {
	RandomPCG random(7);
	const LocalVector<AABB> boxes = _scene(random);
	const Vector3 origin(64, 0, -128);
	const Vector3 eye(30, 12, -90);
	RTSunClearance map;
	// Casters may reach MARGIN out of their boxes, which a low sun carries far.
	for (const float reach : { 300.0f, 1500.0f }) {
		for (const float elevation : { 4.0f, 10.0f, 20.0f, 50.0f, 89.9f }) {
			for (const float radius : { 0.0f, 0.0047f, 0.04f }) {
				const float azimuth = random.randf() * float(Math::TAU);
				const Vector3 sun(Math::cos(Math::deg_to_rad(elevation)) * Math::cos(azimuth), Math::sin(Math::deg_to_rad(elevation)), Math::cos(Math::deg_to_rad(elevation)) * Math::sin(azimuth));
				bool changed = false;
				REQUIRE(map.build(boxes, origin, eye, sun, radius, reach, changed));
				CHECK(changed);
				REQUIRE(map.build(boxes, origin, eye, sun, radius, reach, changed));
				CHECK_FALSE(changed);
				const Vector3 side = sun.cross(Vector3(1, 0, 0)).normalized();
				const Vector3 other = sun.cross(side);
				int clear = 0;
				int free = 0;
				int wrong = 0;
				for (int i = 0; i < 20000; i++) {
					const float turn = random.randf() * float(Math::TAU);
					const float up = random.randf();
					const Vector3 view = Vector3(Math::cos(turn), up, Math::sin(turn)).normalized();
					const Vector3 point = eye + view * (random.randf() * reach);
					const float edge = random.randf() * float(Math::TAU);
					const Vector3 ray = sun * Math::cos(radius) + (side * Math::cos(edge) + other * Math::sin(edge)) * Math::sin(radius);
					bool shaded = false;
					for (const AABB &box : boxes) {
						shaded = shaded || (box.size != Vector3() && box.grow(RTSunClearance::MARGIN).intersects_ray(point, ray));
					}
					const bool says_clear = map.is_clear(point - origin);
					free += shaded ? 0 : 1;
					clear += says_clear ? 1 : 0;
					wrong += says_clear && shaded ? 1 : 0;
				}
				CHECK(wrong == 0);
				if (reach > 1000.0f && elevation > 10.0f && radius < 0.01f) { // Nearer by, the scene fills most of the view.
					CHECK(clear > free * 3 / 4);
				}
			}
		}
	}
}

TEST_CASE("[RenderRaytracing] The sun clearance map leaves every ray without a sun or with a caster without bounds") {
	RTSunClearance map;
	bool changed = false;
	LocalVector<AABB> boxes;
	boxes.push_back(AABB(Vector3(-1, 0, -1), Vector3(2, 5, 2)));
	CHECK_FALSE(map.build(boxes, Vector3(), Vector3(), Vector3(), 0.0f, 1000.0f, changed));
	CHECK_FALSE(map.build(boxes, Vector3(), Vector3(), Vector3(1, 0.001, 0).normalized(), 0.0f, 1000.0f, changed));
	CHECK_FALSE(map.build(boxes, Vector3(), Vector3(), Vector3(0, -1, 0), 0.0f, 1000.0f, changed));
	CHECK(map.build(boxes, Vector3(), Vector3(), Vector3(0, 1, 0), 0.0f, 1000.0f, changed));
	CHECK_FALSE(map.is_clear(Vector3(0, 6, 0)));
	CHECK(map.is_clear(Vector3(0, 7.5, 0)));
	CHECK(map.is_clear(Vector3(100, 1, 0)));
	CHECK(map.open_share(0.0f, 1000.0f) > 0.99f);
	boxes.push_back(AABB(Vector3(0, 0, 0), Vector3(Math::INF, 1, 1)));
	CHECK_FALSE(map.build(boxes, Vector3(), Vector3(), Vector3(0, 1, 0), 0.0f, 1000.0f, changed));
	boxes.clear();
	CHECK(map.build(boxes, Vector3(), Vector3(), Vector3(0, 1, 0), 0.0f, 1000.0f, changed));
	CHECK(map.is_clear(Vector3(0, 1, 0)));
}

} // namespace TestRenderRaytracingSunClearance
