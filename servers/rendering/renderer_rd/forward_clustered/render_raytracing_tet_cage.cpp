/**************************************************************************/
/*  render_raytracing_tet_cage.cpp                                        */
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

#include "render_raytracing_tet_cage.h"

#include "core/math/aabb.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"

namespace {

struct D3 {
	double x = 0.0, y = 0.0, z = 0.0;
	D3() {}
	D3(double p_x, double p_y, double p_z) :
			x(p_x), y(p_y), z(p_z) {}
	explicit D3(const Vector3 &p_v) :
			x(p_v.x), y(p_v.y), z(p_v.z) {}
	D3 operator+(const D3 &p_o) const { return D3(x + p_o.x, y + p_o.y, z + p_o.z); }
	D3 operator-(const D3 &p_o) const { return D3(x - p_o.x, y - p_o.y, z - p_o.z); }
	D3 operator*(double p_s) const { return D3(x * p_s, y * p_s, z * p_s); }
	double dot(const D3 &p_o) const { return x * p_o.x + y * p_o.y + z * p_o.z; }
	D3 cross(const D3 &p_o) const { return D3(y * p_o.z - z * p_o.y, z * p_o.x - x * p_o.z, x * p_o.y - y * p_o.x); }
	Vector3 v() const { return Vector3(real_t(x), real_t(y), real_t(z)); }
};

// A tet's barycentric map: lambda_1..3 = inv * (p - p0), lambda_0 = 1 - their sum.
struct TetMap {
	D3 p0;
	D3 rows[3]; // Rows of the inverse of [p1 - p0, p2 - p0, p3 - p0].

	void set(const D3 p_corners[4]) {
		p0 = p_corners[0];
		const D3 a = p_corners[1] - p0, b = p_corners[2] - p0, c = p_corners[3] - p0;
		const double det = a.dot(b.cross(c));
		const double inv = det != 0.0 ? 1.0 / det : 0.0;
		rows[0] = b.cross(c) * inv;
		rows[1] = c.cross(a) * inv;
		rows[2] = a.cross(b) * inv;
	}
	void lambda(const D3 &p_point, double r_l[4]) const {
		const D3 d = p_point - p0;
		r_l[1] = rows[0].dot(d);
		r_l[2] = rows[1].dot(d);
		r_l[3] = rows[2].dot(d);
		r_l[0] = 1.0 - r_l[1] - r_l[2] - r_l[3];
	}
};

// Kuhn's split of a cube into six tets along its main diagonal: corner bits are x (1), y (2), z (4). Every tet
// runs 0 -> one axis -> two axes -> 7, so neighbouring cubes' split faces match.
static const uint8_t KUHN[6][4] = {
	{ 0, 1, 3, 7 }, // x, y, z
	{ 0, 1, 5, 7 }, // x, z, y
	{ 0, 2, 3, 7 }, // y, x, z
	{ 0, 2, 6, 7 }, // y, z, x
	{ 0, 4, 5, 7 }, // z, x, y
	{ 0, 4, 6, 7 }, // z, y, x
};

struct ClipVertex {
	D3 pos;
	D3 bary; // On the source triangle.
};

constexpr double BARY_QUANTUM = 1e-7;

} // namespace

static uint64_t _cell_key(uint32_t p_x, uint32_t p_y, uint32_t p_z) {
	return uint64_t(p_x) | (uint64_t(p_y) << 21) | (uint64_t(p_z) << 42);
}

RTTetCage rt_build_tet_cage(const Vector3 *p_positions, uint32_t p_vertex_count, const uint32_t *p_indices, uint32_t p_index_count, const RTTetCage::Settings &p_settings) {
	RTTetCage cage;
	const uint32_t triangle_count = (p_indices ? p_index_count : p_vertex_count) / 3;
	if (p_vertex_count == 0 || triangle_count == 0) {
		return cage;
	}
	auto corner = [&](uint32_t p_triangle, int p_k) -> uint32_t {
		return p_indices ? p_indices[p_triangle * 3 + p_k] : p_triangle * 3 + p_k;
	};

	// Grid over the bounds, cubic cells, grown a little so no vertex lies on its outer faces.
	AABB bounds(p_positions[0], Vector3());
	for (uint32_t i = 1; i < p_vertex_count; i++) {
		bounds.expand_to(p_positions[i]);
	}
	const real_t longest = MAX(bounds.get_longest_axis_size(), real_t(1e-4));
	uint32_t max_cells = MAX(p_settings.max_cells_per_axis, 1u);
	if (p_settings.forced_cell_size > 0.0f) {
		// The grid is given (below).
	} else if (p_settings.triangles_per_tet > 0) {
		// Each tet is one TLAS instance per drawn copy, so a small mesh gets few: the finest grid (down to
		// min_cells_per_axis) whose occupied cells, counted by triangle bounds, give at most triangles_per_tet each.
		const uint32_t min_cells = CLAMP(p_settings.min_cells_per_axis, 1u, max_cells);
		const uint64_t tet_budget = MAX(uint64_t(triangle_count) / p_settings.triangles_per_tet, uint64_t(1));
		HashSet<uint64_t> occupied;
		while (max_cells > min_cells) {
			const double c = double(longest) / max_cells * 1.0001;
			occupied.clear();
			for (uint32_t t = 0; t < triangle_count && uint64_t(occupied.size()) * 6 <= tet_budget; t++) {
				Vector3 mn = p_positions[corner(t, 0)], mx = mn;
				for (int k = 1; k < 3; k++) {
					mn = mn.min(p_positions[corner(t, k)]);
					mx = mx.max(p_positions[corner(t, k)]);
				}
				const Vector3 lo = ((mn - bounds.position) / c).floor(), hi = ((mx - bounds.position) / c).floor();
				for (int z = int(lo.z); z <= int(hi.z); z++) {
					for (int y = int(lo.y); y <= int(hi.y); y++) {
						for (int x = int(lo.x); x <= int(hi.x); x++) {
							occupied.insert(_cell_key(uint32_t(x), uint32_t(y), uint32_t(z)));
						}
					}
				}
			}
			if (uint64_t(occupied.size()) * 6 <= tet_budget) {
				break;
			}
			max_cells--;
		}
	}
	if (p_settings.forced_cell_size > 0.0f) {
		cage.cell_size = p_settings.forced_cell_size;
		cage.origin = p_settings.forced_origin;
		for (int a = 0; a < 3; a++) {
			cage.cells[a] = MAX(uint32_t(Math::ceil((bounds.position[a] + bounds.size[a] - cage.origin[a]) / cage.cell_size + 1e-4)), 1u);
		}
	} else {
		cage.cell_size = float(longest / max_cells) * 1.0001f;
		cage.origin = bounds.position - Vector3(1, 1, 1) * (cage.cell_size * 0.0001f);
		for (int a = 0; a < 3; a++) {
			cage.cells[a] = MAX(uint32_t(Math::ceil((bounds.size[a] + cage.cell_size * 0.0002f) / cage.cell_size)), 1u);
		}
	}
	const D3 origin(cage.origin);
	const double cell = cage.cell_size;

	// Kept tets by (cell, Kuhn index), with their pieces; cage vertices by grid corner.
	HashMap<uint64_t, uint32_t> tet_of;
	LocalVector<LocalVector<uint32_t>> tet_triangles; // Piece triangles (3 piece vertex indices each) per kept tet.
	LocalVector<LocalVector<uint32_t>> tet_sources;
	HashMap<uint64_t, uint32_t> cage_vertex_of;
	// A piece vertex on a mesh vertex is that vertex, and one on a mesh edge is shared by the triangles of that edge:
	// every attribute there comes from the edge's two vertices alone. One inside a triangle can only match another of the
	// same triangle: a short list, searched in order.
	LocalVector<uint32_t> piece_of_vertex; // Per mesh vertex, its piece vertex.
	piece_of_vertex.resize(p_vertex_count);
	for (uint32_t &id : piece_of_vertex) {
		id = UINT32_MAX;
	}
	struct EdgeKey {
		uint32_t a = 0, b = 0; // Mesh vertices, a < b.
		int64_t at = 0; // Weight of b.
		bool operator==(const EdgeKey &p_o) const { return a == p_o.a && b == p_o.b && at == p_o.at; }
		uint32_t hash() const { return hash_fmix32(hash_murmur3_one_64(uint64_t(at), hash_murmur3_one_32(b, hash_murmur3_one_32(a)))); }
	};
	HashMap<EdgeKey, uint32_t> piece_on_edge;
	struct LocalVertex {
		int64_t q[3];
		uint32_t id;
	};
	LocalVector<LocalVertex> triangle_vertices;

	// One clipped piece of triangle p_t in tet p_k of cell (p_cx, p_cy, p_cz): fanned, slivers of no area dropped.
	const auto add_piece = [&](uint32_t p_t, uint32_t p_cx, uint32_t p_cy, uint32_t p_cz, int p_k, const D3 p_corners[4], const LocalVector<ClipVertex> &p_poly) {
		const uint64_t tkey = (_cell_key(p_cx, p_cy, p_cz) << 3) | uint64_t(p_k);
		uint32_t ids[16];
		const uint32_t n = MIN(p_poly.size(), 16u);
		bool any = false;
		for (uint32_t f = 1; f + 1 < n; f++) {
			const D3 e1 = p_poly[f].pos - p_poly[0].pos, e2 = p_poly[f + 1].pos - p_poly[0].pos;
			const D3 nrm = e1.cross(e2);
			if (nrm.dot(nrm) > 1e-24 * cell * cell * cell * cell) {
				any = true;
			}
		}
		if (!any) {
			return;
		}
		uint32_t *tet_index = tet_of.getptr(tkey);
		if (!tet_index) {
			const uint32_t index = tet_triangles.size();
			tet_of.insert(tkey, index);
			tet_triangles.push_back(LocalVector<uint32_t>());
			tet_sources.push_back(LocalVector<uint32_t>());
			for (int c = 0; c < 4; c++) {
				const uint8_t bits = KUHN[p_k][c];
				const uint64_t ck = _cell_key(p_cx + ((bits & 1) ? 1 : 0), p_cy + ((bits & 2) ? 1 : 0), p_cz + ((bits & 4) ? 1 : 0));
				uint32_t *cv = cage_vertex_of.getptr(ck);
				if (!cv) {
					cage_vertex_of.insert(ck, cage.cage_vertices.size());
					cage.cage_vertices.push_back(p_corners[c].v());
					cv = cage_vertex_of.getptr(ck);
				}
				cage.tets.push_back(*cv);
			}
			tet_index = tet_of.getptr(tkey);
		}
		for (uint32_t f = 0; f < n; f++) {
			const int64_t q[3] = {
				int64_t(Math::round(p_poly[f].bary.x / BARY_QUANTUM)),
				int64_t(Math::round(p_poly[f].bary.y / BARY_QUANTUM)),
				int64_t(Math::round(p_poly[f].bary.z / BARY_QUANTUM)),
			};
			const int zeros = (q[0] == 0 ? 1 : 0) + (q[1] == 0 ? 1 : 0) + (q[2] == 0 ? 1 : 0);
			uint32_t id = UINT32_MAX;
			uint32_t *shared = nullptr;
			EdgeKey edge;
			if (zeros == 2) {
				shared = &piece_of_vertex[corner(p_t, q[0] != 0 ? 0 : (q[1] != 0 ? 1 : 2))];
				id = *shared;
			} else if (zeros == 1) {
				const int ka = q[0] != 0 ? 0 : 1, kb = q[2] != 0 ? 2 : 1;
				edge.a = corner(p_t, ka);
				edge.b = corner(p_t, kb);
				edge.at = q[kb];
				if (edge.a > edge.b) {
					SWAP(edge.a, edge.b);
					edge.at = q[ka];
				}
				const uint32_t *found = piece_on_edge.getptr(edge);
				id = found ? *found : UINT32_MAX;
			} else {
				for (const LocalVertex &lv : triangle_vertices) {
					if (lv.q[0] == q[0] && lv.q[1] == q[1] && lv.q[2] == q[2]) {
						id = lv.id;
						break;
					}
				}
			}
			if (id == UINT32_MAX) {
				id = cage.positions.size();
				if (shared) {
					*shared = id;
				} else if (zeros == 1) {
					piece_on_edge.insert(edge, id);
				} else {
					triangle_vertices.push_back({ { q[0], q[1], q[2] }, id });
				}
				// On a mesh vertex: that vertex exactly, whichever triangle came first.
				cage.positions.push_back(shared ? p_positions[corner(p_t, q[0] != 0 ? 0 : (q[1] != 0 ? 1 : 2))] : p_poly[f].pos.v());
				cage.vertex_source_triangle.push_back(p_t);
				cage.vertex_barycentric.push_back(shared ? Vector3(q[0] != 0, q[1] != 0, q[2] != 0) : p_poly[f].bary.v());
			}
			ids[f] = id;
		}
		LocalVector<uint32_t> &tris = tet_triangles[*tet_index];
		for (uint32_t f = 1; f + 1 < n; f++) {
			if (ids[0] == ids[f] || ids[f] == ids[f + 1] || ids[0] == ids[f + 1]) {
				continue;
			}
			tris.push_back(ids[0]);
			tris.push_back(ids[f]);
			tris.push_back(ids[f + 1]);
			tet_sources[*tet_index].push_back(p_t);
		}
	};
	const auto tet_corners = [&](const D3 &p_base, int p_k, D3 r_corners[4]) {
		for (int c = 0; c < 4; c++) {
			const uint8_t bits = KUHN[p_k][c];
			r_corners[c] = p_base + D3((bits & 1) ? cell : 0.0, (bits & 2) ? cell : 0.0, (bits & 4) ? cell : 0.0);
		}
	};

	LocalVector<ClipVertex> poly, next;
	for (uint32_t t = 0; t < triangle_count; t++) {
		const uint32_t i0 = corner(t, 0), i1 = corner(t, 1), i2 = corner(t, 2);
		if (i0 >= p_vertex_count || i1 >= p_vertex_count || i2 >= p_vertex_count) {
			continue;
		}
		const D3 v[3] = { D3(p_positions[i0]), D3(p_positions[i1]), D3(p_positions[i2]) };
		if ((v[1] - v[0]).cross(v[2] - v[0]).dot((v[1] - v[0]).cross(v[2] - v[0])) <= 0.0) {
			continue; // No area.
		}
		triangle_vertices.clear();
		uint32_t lo[3], hi[3];
		for (int a = 0; a < 3; a++) {
			const double o = a == 0 ? origin.x : (a == 1 ? origin.y : origin.z);
			double mn = 1e300, mx = -1e300;
			for (int k = 0; k < 3; k++) {
				const double c = a == 0 ? v[k].x : (a == 1 ? v[k].y : v[k].z);
				mn = MIN(mn, c);
				mx = MAX(mx, c);
			}
			lo[a] = uint32_t(CLAMP(int64_t(Math::floor((mn - o) / cell)), int64_t(0), int64_t(cage.cells[a] - 1)));
			hi[a] = uint32_t(CLAMP(int64_t(Math::floor((mx - o) / cell)), int64_t(0), int64_t(cage.cells[a] - 1)));
		}

		// Most triangles are far smaller than a cell and lie inside one tet. In Kuhn's split the tet holding a point is
		// given by the order of its coordinates in the cell (the tet runs 0 -> its first axis -> ... -> 7, so the
		// point's largest coordinate is along the first axis: Freudenthal's point location). When all three corners are
		// in one cell and strictly inside that tet, every other tet of the cell clips the triangle away, and this one
		// keeps it whole: the piece is the triangle itself, as the clip below would give it.
		if (lo[0] == hi[0] && lo[1] == hi[1] && lo[2] == hi[2]) {
			const D3 base = origin + D3(lo[0] * cell, lo[1] * cell, lo[2] * cell);
			const D3 f = v[0] - base;
			int k;
			if (f.x >= f.y) {
				k = f.y >= f.z ? 0 : (f.x >= f.z ? 1 : 4);
			} else {
				k = f.x >= f.z ? 2 : (f.y >= f.z ? 3 : 5);
			}
			D3 corners[4];
			tet_corners(base, k, corners);
			TetMap map;
			map.set(corners);
			// A margin so the neighbouring tets' clips, which find these corners just outside, leave nothing of area.
			constexpr double INSIDE = 1e-7;
			bool inside = true;
			for (int c = 0; c < 3 && inside; c++) {
				double l[4];
				map.lambda(v[c], l);
				inside = l[0] >= INSIDE && l[1] >= INSIDE && l[2] >= INSIDE && l[3] >= INSIDE;
			}
			if (inside) {
				poly.clear();
				poly.push_back({ v[0], D3(1, 0, 0) });
				poly.push_back({ v[1], D3(0, 1, 0) });
				poly.push_back({ v[2], D3(0, 0, 1) });
				add_piece(t, lo[0], lo[1], lo[2], k, corners, poly);
				continue;
			}
		}

		for (uint32_t cz = lo[2]; cz <= hi[2]; cz++) {
			for (uint32_t cy = lo[1]; cy <= hi[1]; cy++) {
				for (uint32_t cx = lo[0]; cx <= hi[0]; cx++) {
					const D3 base = origin + D3(cx * cell, cy * cell, cz * cell);
					for (int k = 0; k < 6; k++) {
						D3 corners[4];
						tet_corners(base, k, corners);
						TetMap map;
						map.set(corners);
						// Sutherland-Hodgman against lambda_i >= 0, carrying the source barycentrics.
						poly.clear();
						poly.push_back({ v[0], D3(1, 0, 0) });
						poly.push_back({ v[1], D3(0, 1, 0) });
						poly.push_back({ v[2], D3(0, 0, 1) });
						for (int plane = 0; plane < 4 && poly.size() >= 3; plane++) {
							next.clear();
							for (uint32_t e = 0; e < poly.size(); e++) {
								const ClipVertex &a = poly[e];
								const ClipVertex &b = poly[(e + 1) % poly.size()];
								double la[4], lb[4];
								map.lambda(a.pos, la);
								map.lambda(b.pos, lb);
								const bool a_in = la[plane] >= 0.0, b_in = lb[plane] >= 0.0;
								if (a_in) {
									next.push_back(a);
								}
								if (a_in != b_in) {
									const double s = la[plane] / (la[plane] - lb[plane]);
									next.push_back({ a.pos + (b.pos - a.pos) * s, a.bary + (b.bary - a.bary) * s });
								}
							}
							SWAP(poly, next);
						}
						if (poly.size() < 3) {
							continue;
						}
						add_piece(t, cx, cy, cz, k, corners, poly);
					}
				}
			}
		}
	}

	// Flatten the pieces in tet order; drop tets whose pieces all collapsed.
	LocalVector<uint32_t> kept_tets;
	cage.tet_first_triangle.push_back(0);
	for (uint32_t i = 0; i < tet_triangles.size(); i++) {
		if (tet_triangles[i].is_empty()) {
			continue;
		}
		for (int c = 0; c < 4; c++) {
			kept_tets.push_back(cage.tets[i * 4 + c]);
		}
		for (uint32_t idx : tet_triangles[i]) {
			cage.indices.push_back(idx);
		}
		for (uint32_t s : tet_sources[i]) {
			cage.triangle_source.push_back(s);
		}
		cage.tet_first_triangle.push_back(cage.indices.size() / 3);
	}
	cage.tets = kept_tets;

	// Nearest mesh vertex of each cage vertex, searched in growing rings of cells.
	HashMap<uint64_t, LocalVector<uint32_t>> vertices_in_cell;
	for (uint32_t i = 0; i < p_vertex_count; i++) {
		const D3 p = D3(p_positions[i]) - origin;
		const uint32_t x = uint32_t(CLAMP(int64_t(p.x / cell), int64_t(0), int64_t(cage.cells[0] - 1)));
		const uint32_t y = uint32_t(CLAMP(int64_t(p.y / cell), int64_t(0), int64_t(cage.cells[1] - 1)));
		const uint32_t z = uint32_t(CLAMP(int64_t(p.z / cell), int64_t(0), int64_t(cage.cells[2] - 1)));
		vertices_in_cell[_cell_key(x, y, z)].push_back(i);
	}
	const int64_t max_ring = int64_t(MAX(cage.cells[0], MAX(cage.cells[1], cage.cells[2]))) + 1;
	cage.cage_nearest_vertex.resize(cage.cage_vertices.size());
	for (uint32_t ci = 0; ci < cage.cage_vertices.size(); ci++) {
		const Vector3 &cp = cage.cage_vertices[ci];
		const D3 rel = D3(cp) - origin;
		const int64_t gx = int64_t(Math::round(rel.x / cell)), gy = int64_t(Math::round(rel.y / cell)), gz = int64_t(Math::round(rel.z / cell));
		uint32_t best = 0;
		double best_d = 1e300;
		for (int64_t r = 0; r <= max_ring; r++) {
			// Ring r's cells lie at least r cells from the corner.
			if (best_d < 1e300 && double(r) * cell > Math::sqrt(best_d)) {
				break;
			}
			for (int64_t z = gz - 1 - r; z <= gz + r; z++) {
				for (int64_t y = gy - 1 - r; y <= gy + r; y++) {
					for (int64_t x = gx - 1 - r; x <= gx + r; x++) {
						// Only the ring's shell: inner cells were seen at a smaller r.
						if (r > 0 && x > gx - 1 - r && x < gx + r && y > gy - 1 - r && y < gy + r && z > gz - 1 - r && z < gz + r) {
							continue;
						}
						if (x < 0 || y < 0 || z < 0 || x >= cage.cells[0] || y >= cage.cells[1] || z >= cage.cells[2]) {
							continue;
						}
						const LocalVector<uint32_t> *list = vertices_in_cell.getptr(_cell_key(uint32_t(x), uint32_t(y), uint32_t(z)));
						if (!list) {
							continue;
						}
						for (uint32_t vi : *list) {
							const double d = (D3(p_positions[vi]) - D3(cp)).dot(D3(p_positions[vi]) - D3(cp));
							if (d < best_d) {
								best_d = d;
								best = vi;
							}
						}
					}
				}
			}
		}
		cage.cage_nearest_vertex[ci] = best;
	}
	return cage;
}

void rt_tet_cage_barycentric(const RTTetCage &p_cage, uint32_t p_tet, const Vector3 &p_point, float r_lambda[4]) {
	D3 corners[4];
	for (int c = 0; c < 4; c++) {
		corners[c] = D3(p_cage.cage_vertices[p_cage.tets[p_tet * 4 + c]]);
	}
	TetMap map;
	map.set(corners);
	double l[4];
	map.lambda(D3(p_point), l);
	for (int c = 0; c < 4; c++) {
		r_lambda[c] = float(l[c]);
	}
}
