/**************************************************************************/
/*  terrain_breakline.h                                                   */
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

#include "core/io/resource.h"
#include "core/templates/local_vector.h"
#include "scene/resources/material.h"

// A breakline (docs/ideas/survey-terrain.md, item 3): a polyline on the ground with a top and a bottom height per
// point, drawn by Landscape3D as a vertical face (a wall, quay or kerb). Its points are in the Landscape3D's own space
// (x, z). The top is on the positive side, where (b - a) x (p - a) > 0 in (x, z): a line running towards +x has its
// top at +z. A closed line joins its last point to its first. An open line's wall tapers to nothing over the last grid
// step at each end (both sides take the mean of the end's top and bottom there), so the ground never cracks past it.
class TerrainBreakline : public Resource {
	GDCLASS(TerrainBreakline, Resource);

	PackedVector2Array points;
	PackedFloat32Array top;
	PackedFloat32Array bottom;
	bool closed = false;
	Ref<Material> material;

protected:
	static void _bind_methods();

public:
	void set_points(const PackedVector2Array &p_points);
	PackedVector2Array get_points() const { return points; }
	void set_top(const PackedFloat32Array &p_top);
	PackedFloat32Array get_top() const { return top; }
	void set_bottom(const PackedFloat32Array &p_bottom);
	PackedFloat32Array get_bottom() const { return bottom; }
	void set_closed(bool p_closed);
	bool is_closed() const { return closed; }
	void set_material(const Ref<Material> &p_material);
	Ref<Material> get_material() const { return material; }
	void add_point(const Vector2 &p_point, float p_top, float p_bottom);
	void clear();
	int get_point_count() const { return points.size(); }
};

// The meshing side (Landscape3D): a breakline cut into segments, and a convex piece of a grid triangle cut by them.
namespace TerrainBreaklineMesh {

struct Segment {
	Vector2 a, b; // the Landscape3D's own (x, z)
	float top_a = 0.0f, top_b = 0.0f;
	float bottom_a = 0.0f, bottom_b = 0.0f;
	int line = 0; // index in Landscape3D.breaklines
	_FORCE_INLINE_ float top(float p_t) const { return top_a + (top_b - top_a) * p_t; }
	_FORCE_INLINE_ float bottom(float p_t) const { return bottom_a + (bottom_b - bottom_a) * p_t; }
	// > 0 on the top side.
	_FORCE_INLINE_ float side(const Vector2 &p) const { return (b - a).cross(p - a); }
};

// A vertex of a piece: a grid vertex (grid >= 0, the mesh's own index) or a point on segment seg at t.
struct Vertex {
	Vector2 p;
	int grid = -1;
	int seg = -1;
	float t = 0.0f;
};

typedef LocalVector<Vertex> Piece;

// Cuts the convex polygon p_poly by the segments p_ids (indices into p_segs) into convex pieces whose sides follow
// every segment that crosses it; a segment's end inside a piece is made a vertex and the piece fanned round it, so the
// cut never runs past the segment. Appends to r_out.
void cut(const Piece &p_poly, const Segment *p_segs, const int *p_ids, int p_count, LocalVector<Piece> &r_out);

// Marks the piece's vertices that lie on one of the segments (a grid vertex exactly on a line) as on it, so they take
// the line's height for the piece's side.
void snap(Piece &r_piece, const Segment *p_segs, const int *p_ids, int p_count);

// The segment nearest to p (of line p_line only, unless -1), its distance and p's parameter along it; -1 when there is
// none. Where two segments of a bend are equally near (at their common point) it is the one p lies more squarely off,
// whose side() is then the line's: the other's straight extension can have p on the wrong side.
int nearest(const Segment *p_segs, int p_count, const Vector2 &p, int p_line, float &r_d, float &r_t);

// The mean of a piece's vertices, which lies inside it.
Vector2 centre(const Piece &p_piece);

// Whether segment p_seg crosses or touches the triangle (bounding box test, then the separating axes).
bool touches(const Segment &p_seg, const Vector2 &p_a, const Vector2 &p_b, const Vector2 &p_c);

// Distance from p to the segment, its parameter along it, and the side.
float distance(const Segment &p_seg, const Vector2 &p, float &r_t);

} // namespace TerrainBreaklineMesh
