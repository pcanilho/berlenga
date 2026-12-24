/**************************************************************************/
/*  terrain_breakline.cpp                                                 */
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

#include "terrain_breakline.h"

#include "core/object/class_db.h"

void TerrainBreakline::set_points(const PackedVector2Array &p_points) {
	points = p_points;
	emit_changed();
}

void TerrainBreakline::set_top(const PackedFloat32Array &p_top) {
	top = p_top;
	emit_changed();
}

void TerrainBreakline::set_bottom(const PackedFloat32Array &p_bottom) {
	bottom = p_bottom;
	emit_changed();
}

void TerrainBreakline::set_closed(bool p_closed) {
	closed = p_closed;
	emit_changed();
}

void TerrainBreakline::set_material(const Ref<Material> &p_material) {
	material = p_material;
	emit_changed();
}

void TerrainBreakline::add_point(const Vector2 &p_point, float p_top, float p_bottom) {
	points.push_back(p_point);
	top.push_back(p_top);
	bottom.push_back(p_bottom);
	emit_changed();
}

void TerrainBreakline::clear() {
	points.clear();
	top.clear();
	bottom.clear();
	emit_changed();
}

void TerrainBreakline::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_points", "points"), &TerrainBreakline::set_points);
	ClassDB::bind_method(D_METHOD("get_points"), &TerrainBreakline::get_points);
	ClassDB::bind_method(D_METHOD("set_top", "heights"), &TerrainBreakline::set_top);
	ClassDB::bind_method(D_METHOD("get_top"), &TerrainBreakline::get_top);
	ClassDB::bind_method(D_METHOD("set_bottom", "heights"), &TerrainBreakline::set_bottom);
	ClassDB::bind_method(D_METHOD("get_bottom"), &TerrainBreakline::get_bottom);
	ClassDB::bind_method(D_METHOD("set_closed", "closed"), &TerrainBreakline::set_closed);
	ClassDB::bind_method(D_METHOD("is_closed"), &TerrainBreakline::is_closed);
	ClassDB::bind_method(D_METHOD("set_material", "material"), &TerrainBreakline::set_material);
	ClassDB::bind_method(D_METHOD("get_material"), &TerrainBreakline::get_material);
	ClassDB::bind_method(D_METHOD("add_point", "point", "top", "bottom"), &TerrainBreakline::add_point);
	ClassDB::bind_method(D_METHOD("clear"), &TerrainBreakline::clear);
	ClassDB::bind_method(D_METHOD("get_point_count"), &TerrainBreakline::get_point_count);
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_VECTOR2_ARRAY, "points", PROPERTY_HINT_NONE, "suffix:m"), "set_points", "get_points");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_FLOAT32_ARRAY, "top", PROPERTY_HINT_NONE, "suffix:m"), "set_top", "get_top");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_FLOAT32_ARRAY, "bottom", PROPERTY_HINT_NONE, "suffix:m"), "set_bottom", "get_bottom");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "closed"), "set_closed", "is_closed");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "material", PROPERTY_HINT_RESOURCE_TYPE, "BaseMaterial3D,ShaderMaterial"), "set_material", "get_material");
}

namespace TerrainBreaklineMesh {

// Lengths are in metres; a point closer than this to a segment's line is on it.
static const float EPS = 1e-4f;

float distance(const Segment &p_seg, const Vector2 &p, float &r_t) {
	const Vector2 d = p_seg.b - p_seg.a;
	const float l2 = d.length_squared();
	r_t = l2 > 0.0f ? CLAMP((p - p_seg.a).dot(d) / l2, 0.0f, 1.0f) : 0.0f;
	return p.distance_to(p_seg.a + d * r_t);
}

bool touches(const Segment &p_seg, const Vector2 &p_a, const Vector2 &p_b, const Vector2 &p_c) {
	const Vector2 lo(MIN(p_a.x, MIN(p_b.x, p_c.x)), MIN(p_a.y, MIN(p_b.y, p_c.y)));
	const Vector2 hi(MAX(p_a.x, MAX(p_b.x, p_c.x)), MAX(p_a.y, MAX(p_b.y, p_c.y)));
	if (MAX(p_seg.a.x, p_seg.b.x) < lo.x - EPS || MIN(p_seg.a.x, p_seg.b.x) > hi.x + EPS || MAX(p_seg.a.y, p_seg.b.y) < lo.y - EPS || MIN(p_seg.a.y, p_seg.b.y) > hi.y + EPS) {
		return false;
	}
	// The segment's own line: the triangle must not lie wholly on one side.
	const float s0 = p_seg.side(p_a), s1 = p_seg.side(p_b), s2 = p_seg.side(p_c);
	const float len = (p_seg.b - p_seg.a).length();
	const float e = EPS * MAX(len, 1e-6f);
	if ((s0 > e && s1 > e && s2 > e) || (s0 < -e && s1 < -e && s2 < -e)) {
		return false;
	}
	// The triangle's edges: the segment must not lie wholly outside one.
	const Vector2 t[3] = { p_a, p_b, p_c };
	const float area = (p_b - p_a).cross(p_c - p_a);
	for (int i = 0; i < 3; i++) {
		const Vector2 u = t[i], v = t[(i + 1) % 3];
		const float elen = (v - u).length();
		const float ea = (v - u).cross(p_seg.a - u) * (area < 0.0f ? -1.0f : 1.0f);
		const float eb = (v - u).cross(p_seg.b - u) * (area < 0.0f ? -1.0f : 1.0f);
		if (ea < -EPS * elen && eb < -EPS * elen) {
			return false;
		}
	}
	return true;
}

static bool _inside(const Piece &p_poly, const Vector2 &p) {
	// Convex, either winding: p is inside (or on the boundary) when it is on the same side of every edge.
	int pos = 0, neg = 0;
	const int n = int(p_poly.size());
	for (int i = 0; i < n; i++) {
		const Vector2 u = p_poly[i].p, v = p_poly[(i + 1) % n].p;
		const float c = (v - u).cross(p - u);
		const float e = EPS * MAX((v - u).length(), 1e-6f);
		if (c > e) {
			pos++;
		} else if (c < -e) {
			neg++;
		}
	}
	return pos == 0 || neg == 0;
}

static bool _on_boundary(const Piece &p_poly, const Vector2 &p) {
	const int n = int(p_poly.size());
	for (int i = 0; i < n; i++) {
		if (p_poly[i].p.distance_to(p) < EPS) {
			return true;
		}
	}
	return false;
}

static void _cut(const Piece &p_in, const Segment *p_segs, const int *p_ids, int p_count, int p_from, LocalVector<Piece> &r_out, int p_depth) {
	if (p_in.size() < 3) {
		return;
	}
	Piece p_poly(p_in);
	for (int k = p_from; k < p_count && p_depth < 64; k++) {
		const int si = p_ids[k];
		const Segment &s = p_segs[si];
		const Vector2 d = s.b - s.a;
		const float len = d.length();
		if (len < EPS) {
			continue;
		}
		const int n = int(p_poly.size());
		// Signed distances to the segment's line; a vertex already on it (cut by it before) is exactly on it.
		LocalVector<float> sd;
		sd.resize(n);
		int pos = 0, neg = 0;
		for (int i = 0; i < n; i++) {
			const Vertex &v = p_poly[i];
			float c = v.seg == si ? 0.0f : d.cross(v.p - s.a) / len;
			if (Math::abs(c) < EPS) {
				c = 0.0f;
			}
			sd[i] = c;
			if (c == 0.0f && v.seg < 0) {
				// A grid vertex on the line (within its segment) takes the line's heights: on the top side the top,
				// on the bottom side the bottom, as a vertex the cut made.
				const float t = (v.p - s.a).dot(d) / (len * len);
				if (t >= -EPS / len && t <= 1.0f + EPS / len) {
					p_poly[i].seg = si;
					p_poly[i].t = CLAMP(t, 0.0f, 1.0f);
				}
			}
			pos += c > 0.0f ? 1 : 0;
			neg += c < 0.0f ? 1 : 0;
		}
		if (pos == 0 || neg == 0) {
			continue; // wholly on one side, or along the line
		}
		// The chord: where the line crosses the boundary, as parameters along the segment.
		float t_lo = 1e30f, t_hi = -1e30f;
		for (int i = 0; i < n; i++) {
			const int j = (i + 1) % n;
			const Vector2 pi = p_poly[i].p;
			if (sd[i] == 0.0f) {
				const float t = (pi - s.a).dot(d) / (len * len);
				t_lo = MIN(t_lo, t);
				t_hi = MAX(t_hi, t);
			}
			if ((sd[i] > 0.0f && sd[j] < 0.0f) || (sd[i] < 0.0f && sd[j] > 0.0f)) {
				const Vector2 x = pi + (p_poly[j].p - pi) * (sd[i] / (sd[i] - sd[j]));
				const float t = (x - s.a).dot(d) / (len * len);
				t_lo = MIN(t_lo, t);
				t_hi = MAX(t_hi, t);
			}
		}
		const float te = EPS / len;
		if (t_hi <= te || t_lo >= 1.0f - te) {
			continue; // the line crosses, the segment does not reach
		}
		// An end of the segment inside the piece (not already one of its vertices): fan round it, then cut each part.
		for (int e = 0; e < 2; e++) {
			const float te_end = e == 0 ? 0.0f : 1.0f;
			const bool short_of = e == 0 ? (t_lo < -te) : (t_hi > 1.0f + te);
			if (!short_of) {
				continue;
			}
			const Vector2 ep = e == 0 ? s.a : s.b;
			if (!_inside(p_poly, ep) || _on_boundary(p_poly, ep)) {
				continue;
			}
			Vertex c;
			c.p = ep;
			c.seg = si;
			c.t = te_end;
			for (int i = 0; i < n; i++) {
				Piece tri;
				tri.push_back(c);
				tri.push_back(p_poly[i]);
				tri.push_back(p_poly[(i + 1) % n]);
				if (Math::abs((tri[1].p - tri[0].p).cross(tri[2].p - tri[0].p)) < EPS * EPS) {
					continue; // the end lies on this side: no area
				}
				_cut(tri, p_segs, p_ids, p_count, k, r_out, p_depth + 1);
			}
			return;
		}
		// The segment spans the chord: split along it.
		Piece a, b;
		for (int i = 0; i < n; i++) {
			const int j = (i + 1) % n;
			const Vertex &vi = p_poly[i];
			if (sd[i] >= 0.0f) {
				a.push_back(vi);
			}
			if (sd[i] <= 0.0f) {
				b.push_back(vi);
			}
			if ((sd[i] > 0.0f && sd[j] < 0.0f) || (sd[i] < 0.0f && sd[j] > 0.0f)) {
				Vertex x;
				x.p = vi.p + (p_poly[j].p - vi.p) * (sd[i] / (sd[i] - sd[j]));
				x.seg = si;
				x.t = CLAMP((x.p - s.a).dot(d) / (len * len), 0.0f, 1.0f);
				a.push_back(x);
				b.push_back(x);
			}
		}
		// A vertex on the line that was a grid vertex or on another segment stays as it is in both.
		_cut(a, p_segs, p_ids, p_count, k + 1, r_out, p_depth + 1);
		_cut(b, p_segs, p_ids, p_count, k + 1, r_out, p_depth + 1);
		return;
	}
	r_out.push_back(Piece());
	r_out[r_out.size() - 1] = p_poly;
}

void cut(const Piece &p_poly, const Segment *p_segs, const int *p_ids, int p_count, LocalVector<Piece> &r_out) {
	// A segment's end on a side of the polygon is one of its vertices: a line that runs along the side (a wall on a
	// cell's diagonal) cuts nothing there, and its bend would be left out of the ground and of the wall.
	Piece poly(p_poly);
	for (int k = 0; k < p_count; k++) {
		const Segment &s = p_segs[p_ids[k]];
		for (int e = 0; e < 2; e++) {
			const Vector2 ep = e == 0 ? s.a : s.b;
			if (_on_boundary(poly, ep)) {
				continue; // a vertex already
			}
			for (uint32_t i = 0; i < poly.size(); i++) {
				const Vector2 u = poly[i].p, d = poly[(i + 1) % poly.size()].p - u;
				const real_t l2 = d.length_squared();
				const real_t t = l2 > 0.0 ? (ep - u).dot(d) / l2 : real_t(0.0);
				if (t <= 0.0 || t >= 1.0 || ep.distance_to(u + d * t) >= EPS) {
					continue;
				}
				Vertex v;
				v.p = ep;
				v.seg = p_ids[k];
				v.t = float(e);
				poly.insert(i + 1, v);
				break;
			}
		}
	}
	_cut(poly, p_segs, p_ids, p_count, 0, r_out, 0);
}

void snap(Piece &r_piece, const Segment *p_segs, const int *p_ids, int p_count) {
	for (Vertex &v : r_piece) {
		if (v.seg >= 0) {
			continue;
		}
		for (int k = 0; k < p_count; k++) {
			float t;
			if (distance(p_segs[p_ids[k]], v.p, t) < EPS) {
				v.seg = p_ids[k];
				v.t = t;
				break;
			}
		}
	}
}

int nearest(const Segment *p_segs, int p_count, const Vector2 &p, int p_line, float &r_d, float &r_t) {
	int best = -1;
	float best_off = 0.0f;
	r_d = 1e30f;
	r_t = 0.0f;
	for (int k = 0; k < p_count; k++) {
		const Segment &s = p_segs[k];
		if (p_line >= 0 && s.line != p_line) {
			continue;
		}
		float t;
		const float d = distance(s, p, t);
		if (d > r_d + EPS) {
			continue;
		}
		// How far p stands off the segment's straight line: of the two at a bend, the larger has the right side.
		const float off = Math::abs(s.side(p)) / MAX(float((s.b - s.a).length()), 1e-6f);
		if (d < r_d - EPS || off > best_off) {
			best = k;
			best_off = off;
			r_d = d;
			r_t = t;
		}
	}
	return best;
}

Vector2 centre(const Piece &p_piece) {
	Vector2 c;
	for (const Vertex &v : p_piece) {
		c += v.p;
	}
	return c / float(MAX(1u, p_piece.size()));
}

} // namespace TerrainBreaklineMesh
