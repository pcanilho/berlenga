/**************************************************************************/
/*  cluster_order.h                                                       */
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

#include "core/templates/local_vector.h"
#include "core/typedefs.h"

// Triangles stored in cluster order, so the clusters need no copy of them (docs/ideas/shared-cluster-indices.md).
//
// A mesh drawn by clusters needs every cluster's triangles side by side. Where the tool that made the mesh wrote them
// that way, the renderer draws the clusters from the mesh's own index buffer. The order also says where each cluster
// starts, with no other data: a triangle's three corners can be written in three rotations that draw the same, and only a
// cluster's first triangle begins with its lowest vertex index. Degenerate triangles come last and belong to no cluster.
//
// Indices that were not written like this give themselves away (a run past the limits, or runs of a few triangles), and
// so does an order whose vertices were renumbered afterwards: the renderer then builds its clusters and keeps a copy.
namespace ClusterOrder {

static constexpr uint32_t MAX_VERTICES = 128;
static constexpr uint32_t MAX_TRIANGLES = 128;
static constexpr float CONE_WEIGHT = 0.25f;
// Levels with fewer triangles stay in vertex cache order: they are drawn whole
// (rendering/gpu_driven/cluster_culling_min_triangles' default).
static constexpr uint32_t MIN_TRIANGLES = 4096;
// Runs shorter than this on average are chance: any order holds a triangle in three that begins with its lowest index.
static constexpr uint32_t MIN_AVERAGE_TRIANGLES = 12;

_FORCE_INLINE_ bool is_degenerate(const uint32_t *p_triangle) {
	return p_triangle[0] == p_triangle[1] || p_triangle[1] == p_triangle[2] || p_triangle[0] == p_triangle[2];
}

_FORCE_INLINE_ bool begins_lowest(const uint32_t *p_triangle) {
	return p_triangle[0] < p_triangle[1] && p_triangle[0] < p_triangle[2];
}

// Rotates a triangle (winding kept) to begin with its lowest vertex index, or not to.
_FORCE_INLINE_ void mark(uint32_t *r_triangle, bool p_first) {
	while (begins_lowest(r_triangle) != p_first) {
		const uint32_t a = r_triangle[0];
		r_triangle[0] = r_triangle[1];
		r_triangle[1] = r_triangle[2];
		r_triangle[2] = a;
	}
}

// The first triangle of every cluster, then the end of the last one. False where the indices are not in cluster order.
inline bool read(const uint32_t *p_indices, uint32_t p_triangle_count, uint32_t p_vertex_count, LocalVector<uint32_t> &r_starts) {
	r_starts.clear();
	uint32_t end = p_triangle_count;
	while (end > 0 && is_degenerate(p_indices + (end - 1) * 3)) {
		end--;
	}
	if (end == 0) {
		return false;
	}
	LocalVector<uint32_t> seen; // The cluster that named a vertex last, + 1.
	seen.resize_initialized(p_vertex_count);
	uint32_t vertices = 0;
	for (uint32_t t = 0; t < end; t++) {
		const uint32_t *triangle = p_indices + t * 3;
		if (is_degenerate(triangle)) {
			return false;
		}
		if (begins_lowest(triangle)) {
			r_starts.push_back(t);
			vertices = 0;
			// Every 1024 clusters, so that a mesh in another order is told apart at once.
			if ((r_starts.size() & 1023) == 0 && t / r_starts.size() < MIN_AVERAGE_TRIANGLES) {
				return false;
			}
		} else if (r_starts.is_empty() || t - r_starts[r_starts.size() - 1] >= MAX_TRIANGLES) {
			return false;
		}
		for (uint32_t k = 0; k < 3; k++) {
			if (triangle[k] >= p_vertex_count) {
				return false;
			}
			if (seen[triangle[k]] != r_starts.size()) {
				seen[triangle[k]] = r_starts.size();
				vertices++;
			}
		}
		if (vertices > MAX_VERTICES) {
			return false;
		}
	}
	if (end / r_starts.size() < MIN_AVERAGE_TRIANGLES) {
		return false;
	}
	r_starts.push_back(end);
	return true;
}

} // namespace ClusterOrder
