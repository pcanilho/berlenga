/**************************************************************************/
/*  test_render_raytracing_tet_cage.cpp                                   */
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

TEST_FORCE_LINK(test_render_raytracing_tet_cage)

#ifdef RD_ENABLED

#include "core/math/vector3i.h"
#include "core/templates/hash_set.h"
#include "servers/rendering/renderer_rd/forward_clustered/render_raytracing_tet_cage.h"

namespace TestRenderRaytracingTetCage {

// A UV sphere and a long sliver crossing many cells: curved, thin and steep triangles.
static void make_mesh(LocalVector<Vector3> &r_positions, LocalVector<uint32_t> &r_indices) {
	const int rings = 12, segments = 20;
	for (int r = 0; r <= rings; r++) {
		const float phi = Math::PI * r / rings;
		for (int s = 0; s < segments; s++) {
			const float theta = Math::TAU * s / segments;
			r_positions.push_back(Vector3(Math::sin(phi) * Math::cos(theta), Math::cos(phi) * 1.7f, Math::sin(phi) * Math::sin(theta)) + Vector3(0.3f, 0.1f, -0.2f));
		}
	}
	for (int r = 0; r < rings; r++) {
		for (int s = 0; s < segments; s++) {
			const uint32_t a = r * segments + s, b = r * segments + (s + 1) % segments;
			const uint32_t c = a + segments, d = b + segments;
			r_indices.push_back(a);
			r_indices.push_back(c);
			r_indices.push_back(b);
			r_indices.push_back(b);
			r_indices.push_back(c);
			r_indices.push_back(d);
		}
	}
	const uint32_t base = r_positions.size();
	r_positions.push_back(Vector3(-1.2f, -1.9f, -1.0f));
	r_positions.push_back(Vector3(1.4f, 1.8f, 0.9f));
	r_positions.push_back(Vector3(1.38f, 1.85f, 0.7f));
	r_indices.push_back(base);
	r_indices.push_back(base + 1);
	r_indices.push_back(base + 2);
}

static Vector3 tri_normal(const Vector3 &p_a, const Vector3 &p_b, const Vector3 &p_c) {
	return (p_b - p_a).cross(p_c - p_a);
}

TEST_CASE("[RenderRaytracing][TetCage] Pieces cover the mesh exactly, inside their tets, with its winding") {
	LocalVector<Vector3> positions;
	LocalVector<uint32_t> indices;
	make_mesh(positions, indices);
	RTTetCage::Settings settings;
	settings.max_cells_per_axis = 7;
	const RTTetCage cage = rt_build_tet_cage(positions.ptr(), positions.size(), indices.ptr(), indices.size(), settings);
	REQUIRE(!cage.is_empty());
	CHECK(cage.tet_count() <= cage.cells[0] * cage.cells[1] * cage.cells[2] * 6);
	CHECK(cage.tet_first_triangle.size() == cage.tet_count() + 1);
	CHECK(cage.tet_first_triangle[cage.tet_count()] == cage.piece_triangle_count());
	CHECK(cage.triangle_source.size() == cage.piece_triangle_count());

	// Area per source triangle.
	LocalVector<double> source_area, piece_area;
	source_area.resize(indices.size() / 3);
	piece_area.resize(indices.size() / 3);
	for (uint32_t t = 0; t < indices.size() / 3; t++) {
		source_area[t] = 0.5 * tri_normal(positions[indices[t * 3]], positions[indices[t * 3 + 1]], positions[indices[t * 3 + 2]]).length();
		piece_area[t] = 0.0;
	}
	bool inside = true, winding = true, barycentric = true, shared = true, every_tet_has_pieces = true;
	for (uint32_t tet = 0; tet < cage.tet_count(); tet++) {
		if (cage.tet_first_triangle[tet] == cage.tet_first_triangle[tet + 1]) {
			every_tet_has_pieces = false;
		}
		for (uint32_t p = cage.tet_first_triangle[tet]; p < cage.tet_first_triangle[tet + 1]; p++) {
			const uint32_t s = cage.triangle_source[p];
			const Vector3 a = cage.positions[cage.indices[p * 3]], b = cage.positions[cage.indices[p * 3 + 1]], c = cage.positions[cage.indices[p * 3 + 2]];
			piece_area[s] += 0.5 * tri_normal(a, b, c).length();
			const Vector3 n_src = tri_normal(positions[indices[s * 3]], positions[indices[s * 3 + 1]], positions[indices[s * 3 + 2]]);
			if (tri_normal(a, b, c).dot(n_src) < 0.0f) {
				winding = false;
			}
			for (int k = 0; k < 3; k++) {
				const uint32_t vi = cage.indices[p * 3 + k];
				float l[4];
				rt_tet_cage_barycentric(cage, tet, cage.positions[vi], l);
				for (int c4 = 0; c4 < 4; c4++) {
					if (l[c4] < -1e-4f) {
						inside = false;
					}
				}
				// A shared vertex names one of its triangles: another one, only for a point on a vertex or an edge both have.
				const uint32_t own = cage.vertex_source_triangle[vi];
				const Vector3 w = cage.vertex_barycentric[vi];
				for (int j = 0; own != s && j < 3; j++) {
					const uint32_t v = indices[own * 3 + j];
					if (w[j] > 1e-6f && v != indices[s * 3] && v != indices[s * 3 + 1] && v != indices[s * 3 + 2]) {
						shared = false;
					}
				}
				const Vector3 rebuilt = positions[indices[own * 3]] * w.x + positions[indices[own * 3 + 1]] * w.y + positions[indices[own * 3 + 2]] * w.z;
				if (rebuilt.distance_to(cage.positions[vi]) > 1e-4f) {
					barycentric = false;
				}
			}
		}
	}
	CHECK(inside);
	CHECK(winding);
	CHECK(barycentric);
	CHECK(shared);
	// Each mesh vertex is one piece vertex.
	LocalVector<uint32_t> uses;
	uses.resize(positions.size());
	for (uint32_t &u : uses) {
		u = 0;
	}
	for (uint32_t vi = 0; vi < cage.positions.size(); vi++) {
		for (int c = 0; c < 3; c++) {
			uses[indices[cage.vertex_source_triangle[vi] * 3 + c]] += cage.vertex_barycentric[vi][c] == 1.0f ? 1 : 0;
		}
	}
	bool once = true;
	for (uint32_t u : uses) {
		once = once && u <= 1;
	}
	CHECK(once);
	CHECK(every_tet_has_pieces);
	// Relative to the triangle, or to a mean one for the float-rounding slivers at the sphere's poles. Piece
	// vertices are stored as floats, so a small piece's area is good to about 1e-4.
	double mean = 0.0;
	for (uint32_t t = 0; t < source_area.size(); t++) {
		mean += source_area[t] / source_area.size();
	}
	double worst = 0.0;
	for (uint32_t t = 0; t < source_area.size(); t++) {
		worst = MAX(worst, Math::abs(piece_area[t] - source_area[t]) / MAX(source_area[t], mean * 1e-3));
	}
	CHECK(worst < 1e-3);
}

TEST_CASE("[RenderRaytracing][TetCage] Cage vertices are shared grid corners with a nearest mesh vertex") {
	LocalVector<Vector3> positions;
	LocalVector<uint32_t> indices;
	make_mesh(positions, indices);
	const RTTetCage cage = rt_build_tet_cage(positions.ptr(), positions.size(), indices.ptr(), indices.size());
	REQUIRE(!cage.is_empty());
	CHECK(cage.cage_nearest_vertex.size() == cage.cage_vertices.size());
	// Corners lie on the grid, each once.
	HashSet<Vector3i> seen;
	bool on_grid = true, unique = true;
	for (const Vector3 &v : cage.cage_vertices) {
		const Vector3 g = (v - cage.origin) / cage.cell_size;
		const Vector3i gi(int(Math::round(g.x)), int(Math::round(g.y)), int(Math::round(g.z)));
		if (Vector3(gi).distance_to(g) > 1e-3f) {
			on_grid = false;
		}
		if (seen.has(gi)) {
			unique = false;
		}
		seen.insert(gi);
	}
	CHECK(on_grid);
	CHECK(unique);
	// The nearest vertex really is the nearest (brute force).
	bool nearest = true;
	for (uint32_t ci = 0; ci < cage.cage_vertices.size(); ci++) {
		float best = 1e30f;
		for (const Vector3 &p : positions) {
			best = MIN(best, p.distance_squared_to(cage.cage_vertices[ci]));
		}
		if (positions[cage.cage_nearest_vertex[ci]].distance_squared_to(cage.cage_vertices[ci]) > best + 1e-6f) {
			nearest = false;
		}
	}
	CHECK(nearest);
	// Tets have positive volume.
	bool volume = true;
	for (uint32_t tet = 0; tet < cage.tet_count(); tet++) {
		const Vector3 p0 = cage.cage_vertices[cage.tets[tet * 4]];
		const Vector3 a = cage.cage_vertices[cage.tets[tet * 4 + 1]] - p0, b = cage.cage_vertices[cage.tets[tet * 4 + 2]] - p0, c = cage.cage_vertices[cage.tets[tet * 4 + 3]] - p0;
		if (Math::abs(a.dot(b.cross(c))) < 1e-9f) {
			volume = false;
		}
	}
	CHECK(volume);
}

TEST_CASE("[RenderRaytracing][TetCage] Empty and degenerate meshes give an empty cage") {
	const Vector3 line[3] = { Vector3(0, 0, 0), Vector3(1, 0, 0), Vector3(2, 0, 0) };
	CHECK(rt_build_tet_cage(line, 3, nullptr, 0).is_empty());
	CHECK(rt_build_tet_cage(nullptr, 0, nullptr, 0).is_empty());
}

} // namespace TestRenderRaytracingTetCage

#endif // RD_ENABLED
