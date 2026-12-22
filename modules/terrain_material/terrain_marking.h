/**************************************************************************/
/*  terrain_marking.h                                                     */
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

#include "core/io/image.h"
#include "core/io/resource.h"
#include "core/variant/typed_array.h"

// A drawn line on the ground (docs/ideas/survey-terrain.md, item 4): road paint or a slab joint, a polyline in world
// (x, z) with a width and an optional dash pattern. TerrainMaterial3D bakes its markings into a two-distance field
// (across the stroke and along it to the nearest dash end), so the paint's edges and its dashes' square ends stay
// sharp up close from a texel of a few centimetres.
class TerrainMarking : public Resource {
	GDCLASS(TerrainMarking, Resource);

	PackedVector2Array points;
	float width = 0.10f; // m: MUTCD 3A.05 normal line 4 to 6 in (10 to 15 cm); Vienna Convention minimum 0.10 m
	Vector2 dash; // dash and gap lengths, m; zero for a solid line
	float dash_offset = 0.0f;
	bool closed = false;
	// White paint at EN 1436 class Q3 (luminance coefficient Qd >= 130 mcd m^-2 lx^-1: a diffuse reflectance pi Qd
	// of about 0.41, linear; 0.674 as this sRGB colour). Roughness: no measured value found; paint is a matte film.
	Color color = Color(0.674, 0.674, 0.674);
	float roughness = 0.7f;

protected:
	static void _bind_methods();

public:
	void set_points(const PackedVector2Array &p_points);
	PackedVector2Array get_points() const { return points; }
	void set_width(float p_width);
	float get_width() const { return width; }
	void set_dash(const Vector2 &p_dash);
	Vector2 get_dash() const { return dash; }
	void set_dash_offset(float p_offset);
	float get_dash_offset() const { return dash_offset; }
	void set_closed(bool p_closed);
	bool is_closed() const { return closed; }
	void set_color(const Color &p_color);
	Color get_color() const { return color; }
	void set_roughness(float p_roughness);
	float get_roughness() const { return roughness; }

	// Bakes p_markings over p_rect into a p_w x p_h RGBA half-float field: r the distance across to the nearest
	// stroke's edge, g the signed distance along it to its nearest dash or line end (both < 0 inside), b its half
	// width, a its paint (an index into r_palette: linear colour, roughness in a), all in metres, clamped to FAR_M.
	// A texel takes the stroke whose rectangle is nearest (max(r, g)). r is the distance to the edge rather than a
	// signed distance to the centre line: a signed one crosses zero between two strokes (a double line's gap) and
	// where a stroke's texels meet the empty field's, and bilinear filtering painted both. Its kink lies on the centre
	// line, inside the paint, so edges stay exact while the stroke is two texels wide or more.
	static const float FAR_M;
	static Ref<Image> bake(const TypedArray<TerrainMarking> &p_markings, const Rect2 &p_rect, int p_w, int p_h, LocalVector<Color> &r_palette);
	// The markings' bounds, grown by their half widths.
	static Rect2 bounds(const TypedArray<TerrainMarking> &p_markings);
};
