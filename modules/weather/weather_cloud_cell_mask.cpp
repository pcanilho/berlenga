/**************************************************************************/
/*  weather_cloud_cell_mask.cpp                                           */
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

// The cells' reach (docs/ideas/clouds.md, "Sky cost: the cells' reach"): each frame a canvas shader marks, per texel of
// the cumulus cell lattice round the camera, which of the nine neighbouring cells can hold a cloud reaching into the
// texel, from the same draw wc_cells makes (WeatherClouds' GLSL, wc_cell_draw) at the largest outline it allows, for
// the clouds' evolve a few frames either side. wc_cells then skips the neighbours whose bit is clear: the cloud is
// the same, the hashes and tests for cells that cannot reach are not run, and a sample whose texel has no bit set
// leaves at once (clear air). A conservative acceleration structure in the spirit of Unreal's empty-space skipping and
// Smolder's brick mask (Mueller, SIGGRAPH Advances 2026), exact by construction.

#include "weather_map_3d.h"
#include "weather_sky_material.h"

#include "scene/3d/camera_3d.h"
#include "scene/gui/color_rect.h"
#include "scene/main/viewport.h"
#include "servers/rendering/rendering_server.h"

static const char *CELL_MASK_HEAD = R"(
shader_type canvas_item;
render_mode unshaded, blend_disabled;

uniform vec2 cm_corner = vec2(0.0); // the window's corner on the cell lattice (cells)
uniform float cm_ahead = 0.0; // the evolve's change over a few frames
)";

static const char *CELL_MASK_BODY = R"(
void fragment() {
	vec2 px = floor(FRAGCOORD.xy);
	vec2 q0 = cm_corner + px / 8.0;
	vec2 q1 = q0 + vec2(1.0 / 8.0);
	ivec2 g = ivec2(floor(q0 + vec2(1.0 / 16.0)));
	int m = 0;
	for (int j = -1; j <= 1; j++) {
		for (int i = -1; i <= 1; i++) {
			int cx = g.x + i;
			int cz = g.y + j;
			for (int k = 0; k < 2; k++) {
				float age;
				int sx;
				int sz;
				wc_cell_draw(cx, cz, cloud_evolve < 0.0 ? cloud_evolve : cloud_evolve + (k == 0 ? -cm_ahead : cm_ahead), age, sx, sz);
				// wc_cells' centre and its outline at the largest it can be (grow 1.3, full age, full keep).
				vec2 centre = vec2(float(cx) + 0.15 + 0.7 * wc_hash2(sx, sz + 3571), float(cz) + 0.15 + 0.7 * wc_hash2(sx - 2713, sz));
				float size = pow(wc_hash2(sx + 1237, sz + 9109), 1.8);
				float r = min((0.2 + 0.55 * size) * 1.3, 0.95) + 1e-3;
				vec2 d = max(max(q0 - centre, centre - q1), vec2(0.0));
				if (dot(d, d) < r * r) {
					m |= 1 << ((j + 1) * 3 + i + 1);
				}
			}
		}
	}
	// The window's corner too (mod 512, plus one so a texture never drawn matches nothing): the sky checks it, so a
	// read a frame out of step with the window falls back to walking every neighbour.
	COLOR = vec4(float(m), mod(cm_corner.x, 512.0) + 1.0, mod(cm_corner.y, 512.0) + 1.0, 1.0);
}
)";

// The cell table (docs/ideas/clouds.md, "Sky cost: the cell table"): per cell of the same window, the draw wc_cells makes
// for it, baked once a frame for the frame's evolve with the same functions (wc_cell_params, wc_cell_bump), so a sample
// reads a cell's cloud in seven texel fetches instead of some twenty hashes, the cover noise at the cell's middle and,
// with storms, its type and base. A cache of a procedural function's per-instance values, as a game's instance buffer
// holds what its vertex shader would otherwise derive per vertex; the same cloud, to the table's half floats.
static const char *CELL_TABLE_HEAD = R"(
shader_type canvas_item;
render_mode unshaded, blend_disabled;

uniform vec2 ct_corner = vec2(0.0); // the window's corner on the cell lattice (cells)
)";

static const char *CELL_TABLE_BODY = R"(
void fragment() {
	vec2 px = floor(FRAGCOORD.xy);
	int k = int(mod(px.x, 7.0));
	int cx = int(ct_corner.x) + int(floor(px.x / 7.0));
	int cz = int(ct_corner.y) + int(px.y);
	vec4 a;
	vec3 b;
	vec2 l;
	int sx;
	int sz;
	wc_cell_params(cx, cz, cloud_evolve, a, b, l, sx, sz);
	vec2 cc = (vec2(float(cx), float(cz)) + 0.5) * cloud_cell_size + cloud_drift;
	vec4 o = a;
	if (k == 1) {
		o = vec4(b, 0.0);
	} else if (k == 2) {
		o = vec4(l, wc_cover_type(cc).x, 0.0);
	} else if (k == 3) {
		o = vec4(cloud_storm_count > 0 || cloud_lake.x > 0.0 ? wc_type_at(cc, 0.0) : 0.0, cloud_storm_count > 0 ? wc_base_at(cc) : 0.0, 0.0, 0.0);
	} else if (k >= 4) {
		o = wc_cell_bump(sx, sz, k - 4);
	}
	COLOR = o;
}
)";

void WeatherMap3D::set_cloud_cell_table(bool p_enabled) {
	cloud_cell_table = p_enabled;
	if (!cloud_cell_table) {
		_free_cloud_cell_table();
	}
}

void WeatherMap3D::_free_cloud_cell_table() {
	if (cell_table_viewport) {
		cell_table_viewport->queue_free();
		cell_table_viewport = nullptr;
	}
	cell_table_material.unref();
	cell_table_params.clear();
	Ref<WeatherSkyMaterial> sky = WeatherSkyMaterial::find_for(this);
	if (sky.is_valid()) {
		RS::get_singleton()->material_set_param(sky->get_rid(), "cloud_cell_table_info", Vector4());
	}
}

void WeatherMap3D::_sky_param_names(const Ref<ShaderMaterial> &p_material, std::initializer_list<const char *> p_own, LocalVector<StringName> &r_names) {
	List<PropertyInfo> params;
	p_material->get_shader()->get_shader_uniform_list(&params);
	r_names.clear();
	for (const PropertyInfo &pi : params) {
		bool own = false;
		for (const char *prefix : p_own) {
			own = own || pi.name.begins_with(prefix);
		}
		if (!own) {
			r_names.push_back(StringName(pi.name));
		}
	}
}

void WeatherMap3D::_copy_sky_params(RID p_sky, RID p_to, const LocalVector<StringName> &p_names) {
	RenderingServer *rs = RS::get_singleton();
	for (const StringName &name : p_names) {
		const Variant v = rs->material_get_param(p_sky, name);
		if (v.get_type() != Variant::NIL) {
			rs->material_set_param(p_to, name, v);
		}
	}
}

// Called by _update_cloud_cell_mask() with the window it baked.
void WeatherMap3D::_update_cloud_cell_table(const Vector2 &p_corner, int p_cells) {
	if (!cloud_cell_table) {
		return;
	}
	Ref<WeatherSkyMaterial> sky = WeatherSkyMaterial::find_for(this);
	if (sky.is_null()) {
		return;
	}
	RenderingServer *rs = RS::get_singleton();
	const RID sky_rid = sky->get_rid();
	if (!cell_table_viewport) {
		Ref<Shader> shader;
		shader.instantiate();
		shader->set_code(String(CELL_TABLE_HEAD) + String(WeatherClouds::GLSL) + String(CELL_TABLE_BODY));
		cell_table_material.instantiate();
		cell_table_material->set_shader(shader);
		SubViewport *vp = memnew(SubViewport);
		vp->set_name("CloudCellTable");
		vp->set_size(Size2i(p_cells * 7, p_cells));
		vp->set_disable_3d(true);
		vp->set_transparent_background(true);
		vp->set_use_hdr_2d(true);
		vp->set_update_mode(SubViewport::UPDATE_ALWAYS);
		ColorRect *rect = memnew(ColorRect);
		rect->set_size(Size2(p_cells * 7, p_cells));
		rect->set_material(cell_table_material);
		vp->add_child(rect);
		add_child(vp, false, INTERNAL_MODE_BACK);
		cell_table_viewport = vp;
		_sky_param_names(cell_table_material, { "ct_", "cloud_cell_table", "cloud_cell_mask" }, cell_table_params);
	}
	// The sky's cloud uniforms as they stand this frame: the cells, the cover and the storms read them.
	const RID own = cell_table_material->get_rid();
	_copy_sky_params(sky_rid, own, cell_table_params);
	const float evolve = rs->material_get_param(sky_rid, "cloud_evolve");
	rs->material_set_param(own, "ct_corner", p_corner);
	rs->material_set_param(sky_rid, "cloud_cell_table", cell_table_viewport->get_texture()->get_rid());
	rs->material_set_param(sky_rid, "cloud_cell_table_info", Vector4(p_corner.x, p_corner.y, float(p_cells), evolve));
}

void WeatherMap3D::set_cloud_cell_mask(bool p_enabled) {
	cloud_cell_mask = p_enabled;
	if (!cloud_cell_mask) {
		_free_cloud_cell_mask();
	}
}

void WeatherMap3D::_free_cloud_cell_mask() {
	if (cell_mask_viewport) {
		cell_mask_viewport->queue_free();
		cell_mask_viewport = nullptr;
	}
	cell_mask_material.unref();
	Ref<WeatherSkyMaterial> sky = WeatherSkyMaterial::find_for(this);
	if (sky.is_valid()) {
		RS::get_singleton()->material_set_param(sky->get_rid(), "cloud_cell_mask_info", Vector4());
	}
}

void WeatherMap3D::_update_cloud_cell_mask() {
	if (!cloud_cell_mask || active != this || !is_inside_tree()) {
		return;
	}
	Ref<WeatherSkyMaterial> sky = WeatherSkyMaterial::find_for(this);
	const Camera3D *cam = get_viewport() ? get_viewport()->get_camera_3d() : nullptr;
	if (sky.is_null() || !cam) {
		return;
	}
	RenderingServer *rs = RS::get_singleton();
	const RID sky_rid = sky->get_rid();
	const int n = kCellMaskResolution;
	if (!cell_mask_viewport) {
		Ref<Shader> shader;
		shader.instantiate();
		shader->set_code(String(CELL_MASK_HEAD) + String(WeatherClouds::GLSL) + String(CELL_MASK_BODY));
		cell_mask_material.instantiate();
		cell_mask_material->set_shader(shader);
		SubViewport *vp = memnew(SubViewport);
		vp->set_name("CloudCellMask");
		vp->set_size(Size2i(n, n));
		vp->set_disable_3d(true);
		vp->set_transparent_background(true);
		vp->set_use_hdr_2d(true);
		vp->set_update_mode(SubViewport::UPDATE_ALWAYS);
		ColorRect *rect = memnew(ColorRect);
		rect->set_size(Size2(n, n));
		rect->set_material(cell_mask_material);
		vp->add_child(rect);
		add_child(vp, false, INTERNAL_MODE_BACK);
		cell_mask_viewport = vp;
	}
	const float cell = rs->material_get_param(sky_rid, "cloud_cell_size");
	const float evolve = rs->material_get_param(sky_rid, "cloud_evolve");
	const Vector2 drift = rs->material_get_param(sky_rid, "cloud_drift");
	const Vector3 stretch = rs->material_get_param(sky_rid, "cloud_stretch");
	if (cell <= 0.0f) {
		return;
	}
	// The camera on the lattice: wc_cells' q, (wc_stretch(xz) - drift) / cell.
	const Vector3 c = cam->get_global_position();
	const Vector2 xz(c.x, c.z);
	const Vector2 sd(stretch.x, stretch.y);
	const Vector2 st = xz + sd * ((xz - drift).dot(sd) * (1.0f / MAX(stretch.z, 1.0f) - 1.0f));
	const Vector2 q = (st - drift) / cell;
	const int cells = n / 8;
	const Vector2 corner = Vector2(Math::floor(q.x), Math::floor(q.y)) - Vector2(cells / 2, cells / 2);
	// A few frames of the evolve either side (the bake and the sky's read may be a frame apart).
	const float ahead = MAX(Math::abs(evolve - cell_mask_evolve) * 4.0f, 1e-4f);
	cell_mask_evolve = evolve;
	const RID own = cell_mask_material->get_rid();
	rs->material_set_param(own, "cloud_evolve", evolve);
	rs->material_set_param(own, "cm_corner", corner);
	rs->material_set_param(own, "cm_ahead", ahead);
	rs->material_set_param(sky_rid, "cloud_cell_mask", cell_mask_viewport->get_texture()->get_rid());
	rs->material_set_param(sky_rid, "cloud_cell_mask_info", Vector4(corner.x, corner.y, float(cells), 1.0f));
	_update_cloud_cell_table(corner, cells);
}
