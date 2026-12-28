/**************************************************************************/
/*  test_drawn_bounds.h                                                   */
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

#include "core/math/transform_3d.h"
#include "tests/test_macros.h"

#include "modules/vegetation/drawn_bounds.h"

namespace TestDrawnBounds {

static void write_copy(float *p_to, const Transform3D &p_transform) {
	for (int row = 0; row < 3; row++) {
		for (int column = 0; column < 3; column++) {
			p_to[row * 4 + column] = p_transform.basis.rows[row][column];
		}
		p_to[row * 4 + 3] = p_transform.origin[row];
	}
}

TEST_CASE("[Vegetation] The box of leaves in the air holds each of them and none left out") {
	const AABB mesh(Vector3(-0.1, 0, -0.5), Vector3(0.2, 0.05, 1.5));
	float buffer[36];
	const Transform3D near_leaf(Basis(Vector3(1, 2, 3).normalized(), 0.7).scaled(Vector3(2, 2, 2)), Vector3(10.2, 3.4, -5.1));
	const Transform3D high_leaf(Basis(Vector3(0, 0, 1), 1.3), Vector3(-4.3, 17.8, 8.9));
	write_copy(buffer, near_leaf);
	write_copy(buffer + 12, Transform3D(Basis::from_scale(Vector3(1, 1, 1) * LEFT_OUT_SCALE), Vector3(0, 900, 0)));
	write_copy(buffer + 24, high_leaf);
	AABB bounds;
	REQUIRE(drawn_bounds(buffer, 3, mesh, bounds));
	CHECK(bounds.encloses(near_leaf.xform(mesh)));
	CHECK(bounds.encloses(high_leaf.xform(mesh)));
	CHECK(bounds.get_end().y < 21);
	CHECK(bounds.position == bounds.position.floor());

	CHECK_FALSE(drawn_bounds(buffer + 12, 1, mesh, bounds));
	CHECK_FALSE(drawn_bounds(buffer, 0, mesh, bounds));
}

} // namespace TestDrawnBounds
