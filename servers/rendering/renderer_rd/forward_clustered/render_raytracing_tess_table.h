/**************************************************************************/
/*  render_raytracing_tess_table.h                                        */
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

#include "core/math/vector2.h"
#include "core/typedefs.h"

// The triangle tessellation table of tessellated displacement (docs/ideas/tessellated-displacement.md): for every
// combination of edge segment counts up to MAX_SEGMENTS, a pattern of barycentric vertices and triangles that splits
// edge k into exactly that many equal segments, so neighbours sharing an edge match without cracks (Karis, "How to
// tessellate", 2026). The data is NVIDIA's open table from vk_tessellated_clusters (thirdparty/nv_tessellation_table).
//
// Vertex k of the base triangle is barycentric corner k: (0,0), (1,0), (0,1) in (u, v). Edge k runs from corner k to
// corner (k + 1) % 3. Only sorted factors (edge 0 >= edge 1 >= edge 2) are stored; lookup() rotates and mirrors others.
class RTTessTable {
public:
	static constexpr uint32_t MAX_SEGMENTS = 11;
	static constexpr uint32_t COORD_ONE = 1 << 15; // A barycentric of 1 in the packed vertices.

	struct Pattern {
		uint32_t first_triangle = 0;
		uint32_t first_vertex = 0;
		uint32_t triangle_count = 0;
		uint32_t vertex_count = 0;
	};

	// Factors of any order: the stored pattern and how to place it. The pattern's corner k sits on the base
	// triangle's corner corners[k].
	struct Lookup {
		uint32_t config = 0;
		uint8_t corners[3] = { 0, 1, 2 };
		bool mirrored = false; // Corners 1 and 2 swapped: triangles must flip winding.
	};

	static uint32_t get_config_count();
	static uint32_t get_vertex_count();
	static uint32_t get_triangle_count();
	// p_a >= p_b >= p_c >= 1, each at most MAX_SEGMENTS.
	static uint32_t config_index(uint32_t p_a, uint32_t p_b, uint32_t p_c);
	static Pattern get_pattern(uint32_t p_config);
	// Packed as the table stores it: u in the low 16 bits, v in the high, COORD_ONE = 1.
	static uint32_t get_vertex_packed(uint32_t p_vertex);
	static Vector2 get_vertex(uint32_t p_vertex);
	// Pattern-local corner indices, counter-clockwise.
	static void get_triangle(uint32_t p_triangle, uint32_t r_indices[3]);
	static Lookup lookup(uint32_t p_edge0, uint32_t p_edge1, uint32_t p_edge2);
};
