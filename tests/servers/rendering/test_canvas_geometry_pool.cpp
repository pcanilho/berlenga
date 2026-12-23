/**************************************************************************/
/*  test_canvas_geometry_pool.cpp                                         */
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

TEST_FORCE_LINK(test_canvas_geometry_pool)

#include "servers/rendering/renderer_rd/storage_rd/canvas_geometry_pool.h"

namespace TestCanvasGeometryPool {

using Span = CanvasGeometryPool::Span;

TEST_CASE("[CanvasGeometryPool] Written ranges far apart are sent apart, near or overlapping ones together") {
	const uint32_t join = CanvasGeometryPool::JOIN_BYTES;
	LocalVector<Span> spans;
	CanvasGeometryPool::join_spans(spans);
	CHECK(spans.is_empty());

	// Out of order: a pair JOIN_BYTES apart, one a step farther, a range written twice, one inside another.
	spans.push_back({ 100000, 100064 });
	spans.push_back({ 64 + join, 128 + join });
	spans.push_back({ 0, 64 });
	spans.push_back({ 100000, 100064 });
	spans.push_back({ 128 + 2 * join + 16, 4096 });
	spans.push_back({ 50000, 60000 });
	spans.push_back({ 51000, 51016 });
	CanvasGeometryPool::join_spans(spans);
	REQUIRE(spans.size() == 4);
	CHECK(spans[0].from == 0);
	CHECK(spans[0].to == 128 + join);
	CHECK(spans[1].from == 128 + 2 * join + 16);
	CHECK(spans[1].to == 4096);
	CHECK(spans[2].from == 50000);
	CHECK(spans[2].to == 60000);
	CHECK(spans[3].from == 100000);
	CHECK(spans[3].to == 100064);
}

} // namespace TestCanvasGeometryPool
