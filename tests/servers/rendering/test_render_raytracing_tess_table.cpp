/**************************************************************************/
/*  test_render_raytracing_tess_table.cpp                                 */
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

TEST_FORCE_LINK(test_render_raytracing_tess_table)

#ifdef RD_ENABLED

#include "servers/rendering/renderer_rd/forward_clustered/render_raytracing_tess_table.h"

namespace TestRenderRaytracingTessTable {

static constexpr uint32_t ONE = RTTessTable::COORD_ONE;

// Where a packed vertex lies on edge k (corner k to corner k + 1), as the fraction from corner k; -1 when off it.
static int64_t edge_position(uint32_t p_packed, uint32_t p_edge) {
	const int64_t u = p_packed & 0xFFFF;
	const int64_t v = p_packed >> 16;
	switch (p_edge) {
		case 0: // (0,0) -> (1,0)
			return v == 0 ? u : -1;
		case 1: // (1,0) -> (0,1)
			return u + v == ONE ? v : -1;
		default: // (0,1) -> (0,0)
			return u == 0 ? ONE - v : -1;
	}
}

TEST_CASE("[RTTessTable] Every config of sorted factors is stored, in order") {
	CHECK(RTTessTable::get_config_count() == 286);
	uint32_t expected = 0;
	for (uint32_t a = 1; a <= RTTessTable::MAX_SEGMENTS; a++) {
		for (uint32_t b = 1; b <= a; b++) {
			for (uint32_t c = 1; c <= b; c++) {
				CHECK(RTTessTable::config_index(a, b, c) == expected);
				expected++;
			}
		}
	}
}

TEST_CASE("[RTTessTable] Patterns cover the triangle, counter-clockwise, with equal segments on each edge") {
	for (uint32_t a = 1; a <= RTTessTable::MAX_SEGMENTS; a++) {
		for (uint32_t b = 1; b <= a; b++) {
			for (uint32_t c = 1; c <= b; c++) {
				const RTTessTable::Pattern pattern = RTTessTable::get_pattern(RTTessTable::config_index(a, b, c));
				REQUIRE(pattern.triangle_count > 0);
				CHECK(pattern.triangle_count <= 128);
				CHECK(pattern.vertex_count <= 256);
				CHECK(pattern.first_vertex + pattern.vertex_count <= RTTessTable::get_vertex_count());
				CHECK(pattern.first_triangle + pattern.triangle_count <= RTTessTable::get_triangle_count());

				// Twice the area of the base triangle, in packed units.
				double area = 0.0;
				bool ccw = true;
				bool in_range = true;
				for (uint32_t t = 0; t < pattern.triangle_count; t++) {
					uint32_t idx[3];
					RTTessTable::get_triangle(pattern.first_triangle + t, idx);
					Vector2 p[3];
					for (uint32_t k = 0; k < 3; k++) {
						in_range = in_range && idx[k] < pattern.vertex_count;
						p[k] = RTTessTable::get_vertex(pattern.first_vertex + MIN(idx[k], pattern.vertex_count - 1));
					}
					const double cross = double((p[1] - p[0]).cross(p[2] - p[0]));
					ccw = ccw && cross > 0.0;
					area += cross;
				}
				CHECK(in_range);
				CHECK(ccw);
				CHECK(area == doctest::Approx(1.0).epsilon(1e-3));

				// Edge k carries factor + 1 vertices at i / factor of its length: neighbours meet without cracks.
				const uint32_t factors[3] = { a, b, c };
				for (uint32_t e = 0; e < 3; e++) {
					uint32_t found = 0;
					bool even = true;
					for (uint32_t i = 0; i < pattern.vertex_count; i++) {
						const int64_t at = edge_position(RTTessTable::get_vertex_packed(pattern.first_vertex + i), e);
						if (at < 0) {
							continue;
						}
						found++;
						const double steps = double(at) * factors[e] / ONE;
						even = even && Math::abs(steps - Math::round(steps)) * ONE / factors[e] <= 1.0;
					}
					CHECK_MESSAGE(found == factors[e] + 1, "config ", a, " ", b, " ", c, " edge ", e);
					CHECK(even);
				}
			}
		}
	}
}

TEST_CASE("[RTTessTable] Lookup places any factor order on a stored pattern") {
	for (uint32_t f0 = 1; f0 <= RTTessTable::MAX_SEGMENTS; f0++) {
		for (uint32_t f1 = 1; f1 <= RTTessTable::MAX_SEGMENTS; f1++) {
			for (uint32_t f2 = 1; f2 <= RTTessTable::MAX_SEGMENTS; f2++) {
				const uint32_t base[3] = { f0, f1, f2 };
				const RTTessTable::Lookup lookup = RTTessTable::lookup(f0, f1, f2);
				// Pattern edge k runs from its corner k to corner k + 1: that's the base edge between those corners.
				const RTTessTable::Pattern pattern = RTTessTable::get_pattern(lookup.config);
				uint32_t pattern_factors[3];
				for (uint32_t k = 0; k < 3; k++) {
					const uint32_t from = lookup.corners[k];
					const uint32_t to = lookup.corners[(k + 1) % 3];
					// Base edge e joins corners e and e + 1.
					const uint32_t e = ((from + 1) % 3 == to) ? from : to;
					pattern_factors[k] = base[e];
				}
				CHECK(pattern_factors[0] >= pattern_factors[1]);
				CHECK(pattern_factors[1] >= pattern_factors[2]);
				CHECK(lookup.config == RTTessTable::config_index(pattern_factors[0], pattern_factors[1], pattern_factors[2]));
				// Mirrored exactly when the corners run the other way round.
				const bool reversed = (lookup.corners[0] + 1) % 3 != lookup.corners[1];
				CHECK(lookup.mirrored == reversed);
				CHECK(pattern.triangle_count > 0);
			}
		}
	}
	// Out of range factors clamp.
	CHECK(RTTessTable::lookup(0, 40, 3).config == RTTessTable::config_index(RTTessTable::MAX_SEGMENTS, 3, 1));
}

} // namespace TestRenderRaytracingTessTable

#endif // RD_ENABLED
