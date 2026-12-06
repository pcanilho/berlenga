/**************************************************************************/
/*  render_raytracing_tess_table.cpp                                      */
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

#include "render_raytracing_tess_table.h"

#include "core/error/error_macros.h"

namespace nv_tess {
#include "thirdparty/nv_tessellation_table/tessellation_table_nv_raw.hpp"
} // namespace nv_tess

using namespace nv_tess::tessellation_table;

uint32_t RTTessTable::get_config_count() {
	return max_configs;
}

uint32_t RTTessTable::get_vertex_count() {
	return max_vertices;
}

uint32_t RTTessTable::get_triangle_count() {
	return max_triangles;
}

uint32_t RTTessTable::config_index(uint32_t p_a, uint32_t p_b, uint32_t p_c) {
	ERR_FAIL_COND_V(p_c < 1 || p_b < p_c || p_a < p_b || p_a > MAX_SEGMENTS, 0);
	// Configs run a = 1.., then b = 1..a, then c = 1..b.
	const uint32_t before_a = (p_a - 1) * p_a * (p_a + 1) / 6;
	const uint32_t before_b = (p_b - 1) * p_b / 2;
	return before_a + before_b + (p_c - 1);
}

RTTessTable::Pattern RTTessTable::get_pattern(uint32_t p_config) {
	ERR_FAIL_UNSIGNED_INDEX_V(p_config, max_configs, Pattern());
	Pattern pattern;
	pattern.first_triangle = configs[p_config * 4 + 0];
	pattern.first_vertex = configs[p_config * 4 + 1];
	pattern.triangle_count = configs[p_config * 4 + 2];
	pattern.vertex_count = configs[p_config * 4 + 3];
	return pattern;
}

uint32_t RTTessTable::get_vertex_packed(uint32_t p_vertex) {
	ERR_FAIL_UNSIGNED_INDEX_V(p_vertex, max_vertices, 0);
	return vertices[p_vertex];
}

Vector2 RTTessTable::get_vertex(uint32_t p_vertex) {
	const uint32_t packed = get_vertex_packed(p_vertex);
	return Vector2(real_t(packed & 0xFFFF), real_t(packed >> 16)) / real_t(COORD_ONE);
}

void RTTessTable::get_triangle(uint32_t p_triangle, uint32_t r_indices[3]) {
	ERR_FAIL_UNSIGNED_INDEX(p_triangle, max_triangles);
	const uint32_t packed = triangles[p_triangle];
	r_indices[0] = packed & 0xFF;
	r_indices[1] = (packed >> 8) & 0xFF;
	r_indices[2] = (packed >> 16) & 0xFF;
}

RTTessTable::Lookup RTTessTable::lookup(uint32_t p_edge0, uint32_t p_edge1, uint32_t p_edge2) {
	uint32_t f[3] = { CLAMP(p_edge0, 1u, MAX_SEGMENTS), CLAMP(p_edge1, 1u, MAX_SEGMENTS), CLAMP(p_edge2, 1u, MAX_SEGMENTS) };
	Lookup result;
	// Rotate the largest edge to edge 0 (as vk_tessellated_clusters' tess_getConfig()).
	uint32_t rotation = 0;
	if (f[1] >= f[0] && f[1] >= f[2]) {
		rotation = 1;
	} else if (f[2] >= f[0] && f[2] >= f[1]) {
		rotation = 2;
	}
	uint32_t r[3] = { f[rotation], f[(rotation + 1) % 3], f[(rotation + 2) % 3] };
	for (uint32_t k = 0; k < 3; k++) {
		result.corners[k] = uint8_t((k + rotation) % 3);
	}
	if (r[2] > r[1]) {
		// Mirror: swap corners 0 and 1 so edge 0 keeps its corners, edges 1 and 2 trade places.
		const uint32_t t = r[1];
		r[1] = r[2];
		r[2] = t;
		const uint8_t c = result.corners[0];
		result.corners[0] = result.corners[1];
		result.corners[1] = c;
		result.mirrored = true;
	}
	result.config = config_index(r[0], r[1], r[2]);
	return result;
}
