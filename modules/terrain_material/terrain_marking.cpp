/**************************************************************************/
/*  terrain_marking.cpp                                                   */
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

#include "terrain_marking.h"

#include "core/object/class_db.h"

const float TerrainMarking::FAR_M = 4.0f;

void TerrainMarking::set_points(const PackedVector2Array &p_points) {
	points = p_points;
	emit_changed();
}

void TerrainMarking::set_width(float p_width) {
	width = MAX(p_width, 0.001f);
	emit_changed();
}

void TerrainMarking::set_dash(const Vector2 &p_dash) {
	dash = Vector2(MAX(p_dash.x, 0.0f), MAX(p_dash.y, 0.0f));
	emit_changed();
}

void TerrainMarking::set_dash_offset(float p_offset) {
	dash_offset = p_offset;
	emit_changed();
}

void TerrainMarking::set_closed(bool p_closed) {
	closed = p_closed;
	emit_changed();
}

void TerrainMarking::set_color(const Color &p_color) {
	color = p_color;
	emit_changed();
}

void TerrainMarking::set_roughness(float p_roughness) {
	roughness = CLAMP(p_roughness, 0.0f, 1.0f);
	emit_changed();
}

Rect2 TerrainMarking::bounds(const TypedArray<TerrainMarking> &p_markings) {
	Rect2 r;
	bool any = false;
	for (int i = 0; i < p_markings.size(); i++) {
		const Ref<TerrainMarking> m = p_markings[i];
		if (m.is_null()) {
			continue;
		}
		for (const Vector2 &p : m->get_points()) {
			const Rect2 q(p - Vector2(m->get_width(), m->get_width()) * 0.5f, Vector2(m->get_width(), m->get_width()));
			r = any ? r.merge(q) : q;
			any = true;
		}
	}
	return r;
}

Ref<Image> TerrainMarking::bake(const TypedArray<TerrainMarking> &p_markings, const Rect2 &p_rect, int p_w, int p_h, LocalVector<Color> &r_palette) {
	r_palette.clear();
	if (p_w <= 0 || p_h <= 0 || p_rect.size.x <= 0.0f || p_rect.size.y <= 0.0f) {
		return Ref<Image>();
	}
	const size_t n = size_t(p_w) * p_h;
	LocalVector<float> fr, fg, fb, fa, score;
	fr.resize(n);
	fg.resize(n);
	fb.resize(n);
	fa.resize(n);
	score.resize(n);
	for (size_t i = 0; i < n; i++) {
		fr[i] = FAR_M;
		fg[i] = FAR_M;
		fb[i] = 0.0f;
		fa[i] = 0.0f;
		score[i] = FAR_M;
	}
	const Vector2 texel(p_rect.size.x / p_w, p_rect.size.y / p_h);
	for (int mi = 0; mi < p_markings.size(); mi++) {
		const Ref<TerrainMarking> m = p_markings[mi];
		if (m.is_null() || m->points.size() < 2) {
			continue;
		}
		// Its paint: the palette holds up to 16 (colour, roughness) pairs; more share the last.
		const Color paint(m->color.r, m->color.g, m->color.b, m->roughness);
		int pi = r_palette.find(paint);
		if (pi < 0) {
			if (r_palette.size() < 16) {
				r_palette.push_back(paint);
			}
			pi = int(r_palette.size()) - 1;
		}
		const PackedVector2Array &pts = m->points;
		const int np = pts.size();
		const bool closed = m->closed && np >= 3;
		const int count = closed ? np : np - 1;
		float total = 0.0f;
		for (int k = 0; k < count; k++) {
			total += pts[k].distance_to(pts[(k + 1) % np]);
		}
		const float hw = 0.5f * m->width;
		const float period = m->dash.x + m->dash.y;
		const bool dashed = m->dash.x > 0.0f && m->dash.y > 0.0f;
		// Texels this far from a stroke keep FAR_M: their value only has to say "outside".
		const float reach = hw + 2.0f * MAX(texel.x, texel.y) + 0.25f;
		float s0 = 0.0f;
		for (int k = 0; k < count; k++) {
			const Vector2 a = pts[k], b = pts[(k + 1) % np];
			const Vector2 d = b - a;
			const float len = d.length();
			if (len < 1e-5f) {
				continue;
			}
			const Vector2 u = d / len;
			const Vector2 lo = Vector2(MIN(a.x, b.x), MIN(a.y, b.y)) - Vector2(reach, reach) - p_rect.position;
			const Vector2 hi = Vector2(MAX(a.x, b.x), MAX(a.y, b.y)) + Vector2(reach, reach) - p_rect.position;
			const int x0 = MAX(int(Math::floor(lo.x / texel.x)), 0), x1 = MIN(int(Math::ceil(hi.x / texel.x)), p_w - 1);
			const int y0 = MAX(int(Math::floor(lo.y / texel.y)), 0), y1 = MIN(int(Math::ceil(hi.y / texel.y)), p_h - 1);
			for (int y = y0; y <= y1; y++) {
				for (int x = x0; x <= x1; x++) {
					const Vector2 p = p_rect.position + Vector2((x + 0.5f) * texel.x, (y + 0.5f) * texel.y);
					const float along = (p - a).dot(u);
					const float t = CLAMP(along, 0.0f, len);
					// Across: signed distance to the segment's line inside its span, to its nearer end past it (a joint's
					// outside), so neighbouring segments meet without a gap.
					const float cr = u.cross(p - a);
					const float across = (along >= 0.0f && along <= len) ? cr : SIGN(cr) * p.distance_to(a + u * t);
					const float s = s0 + along; // arc length (past the segment's span: its extension)
					float g = -FAR_M;
					if (dashed) {
						const float ph = Math::fposmod(s - m->dash_offset, period);
						g = ph < m->dash.x ? -MIN(ph, m->dash.x - ph) : MIN(ph - m->dash.x, period - ph);
					}
					if (!closed) {
						g = MAX(g, MAX(-s, s - total)); // square ends
					}
					const float sc = MAX(Math::abs(across) - hw, g);
					const size_t i = size_t(y) * p_w + x;
					if (sc >= score[i] || Math::abs(across) > reach) {
						continue;
					}
					score[i] = sc;
					fr[i] = CLAMP(Math::abs(across) - hw, -FAR_M, FAR_M);
					fg[i] = CLAMP(g, -FAR_M, FAR_M);
					fb[i] = hw;
					fa[i] = float(pi);
				}
			}
			s0 += len;
		}
	}
	PackedByteArray data;
	data.resize(n * 8);
	uint16_t *w = reinterpret_cast<uint16_t *>(data.ptrw());
	for (size_t i = 0; i < n; i++) {
		w[i * 4 + 0] = Math::make_half_float(fr[i]);
		w[i * 4 + 1] = Math::make_half_float(fg[i]);
		w[i * 4 + 2] = Math::make_half_float(fb[i]);
		w[i * 4 + 3] = Math::make_half_float(fa[i]);
	}
	return Image::create_from_data(p_w, p_h, false, Image::FORMAT_RGBAH, data);
}

void TerrainMarking::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_points", "points"), &TerrainMarking::set_points);
	ClassDB::bind_method(D_METHOD("get_points"), &TerrainMarking::get_points);
	ClassDB::bind_method(D_METHOD("set_width", "width"), &TerrainMarking::set_width);
	ClassDB::bind_method(D_METHOD("get_width"), &TerrainMarking::get_width);
	ClassDB::bind_method(D_METHOD("set_dash", "dash"), &TerrainMarking::set_dash);
	ClassDB::bind_method(D_METHOD("get_dash"), &TerrainMarking::get_dash);
	ClassDB::bind_method(D_METHOD("set_dash_offset", "offset"), &TerrainMarking::set_dash_offset);
	ClassDB::bind_method(D_METHOD("get_dash_offset"), &TerrainMarking::get_dash_offset);
	ClassDB::bind_method(D_METHOD("set_closed", "closed"), &TerrainMarking::set_closed);
	ClassDB::bind_method(D_METHOD("is_closed"), &TerrainMarking::is_closed);
	ClassDB::bind_method(D_METHOD("set_color", "color"), &TerrainMarking::set_color);
	ClassDB::bind_method(D_METHOD("get_color"), &TerrainMarking::get_color);
	ClassDB::bind_method(D_METHOD("set_roughness", "roughness"), &TerrainMarking::set_roughness);
	ClassDB::bind_method(D_METHOD("get_roughness"), &TerrainMarking::get_roughness);
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_VECTOR2_ARRAY, "points", PROPERTY_HINT_NONE, "suffix:m"), "set_points", "get_points");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "width", PROPERTY_HINT_RANGE, "0.001,2,0.001,or_greater,suffix:m"), "set_width", "get_width");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "dash", PROPERTY_HINT_NONE, "suffix:m"), "set_dash", "get_dash");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "dash_offset", PROPERTY_HINT_NONE, "suffix:m"), "set_dash_offset", "get_dash_offset");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "closed"), "set_closed", "is_closed");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "color", PROPERTY_HINT_COLOR_NO_ALPHA), "set_color", "get_color");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "roughness", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_roughness", "get_roughness");
}
