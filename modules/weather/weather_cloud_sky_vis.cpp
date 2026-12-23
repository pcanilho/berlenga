/**************************************************************************/
/*  weather_cloud_sky_vis.cpp                                             */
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

// The clouds' sky visibility baked round the camera (docs/ideas/clouds.md, "Sky cost: the sky's light from a baked
// field"; Nubis Cubed, Schneider 2023: the ambient from the summed density toward the sky, stored in voxels). Per voxel
// of a 64 m grid, the optical depths the cumulus march reads for its sky light: straight up at the occlusion's reach,
// at the same reach 35 degrees up toward three azimuths a third of a turn apart (the march fits the three with a first
// order Fourier series and reads it toward the camera and either side), and the 100 m read straight up. The probes
// reach 250 m, four voxels, so the grid holds them without aliasing (voxel cone tracing reads at the cone's width,
// Crassin et al. 2011). A canvas shader runs the sky's own cloud functions (WeatherClouds::GLSL, the sky's uniforms
// copied over) into an atlas, one tile pair per level; two atlases take turns, the sky reading the last finished while
// the other bakes, and the read slides with the clouds' drift since the bake, as the light grid's.

#include "weather_map_3d.h"
#include "weather_sky_material.h"

#include "core/config/engine.h"
#include "scene/gui/color_rect.h"
#include "scene/main/viewport.h"
#include "servers/rendering/rendering_server.h"

static const char *SKY_VIS_HEAD = R"(
shader_type canvas_item;
render_mode unshaded, blend_disabled;

uniform vec4 sv_bake_box = vec4(0.0, 0.0, 64.0, 192.0); // corner x, z (m), texel (m), texels across
uniform vec2 sv_bake_y = vec2(0.0, 50.0); // the levels' bottom, spacing (m)
uniform float sv_reach = 250.0; // cloud_sky_occlusion_reach
)";

// Atlas: 4 levels across, 8 down; each level a pair of tiles side by side, the probes (up, azimuths 0, 120, 240 degrees)
// on the left, the 100 m read straight up on the right.
static const char *SKY_VIS_BODY = R"(
float sv_tau(vec3 p, vec3 d, float l) {
	vec3 q = p + d * l;
	return wc_extinction(q, wc_cover_type(q.xz), false, l) * l;
}

void fragment() {
	float n = sv_bake_box.w;
	vec2 px = floor(FRAGCOORD.xy);
	vec2 tile = floor(px / vec2(2.0 * n, n));
	vec2 in_tile = px - tile * vec2(2.0 * n, n);
	bool right = in_tile.x >= n;
	vec2 cell = in_tile - vec2(right ? n : 0.0, 0.0) + 0.5;
	float level = tile.y * 4.0 + tile.x;
	vec3 p = vec3(sv_bake_box.x + cell.x * sv_bake_box.z, sv_bake_y.x + (level + 0.5) * sv_bake_y.y, sv_bake_box.y + cell.y * sv_bake_box.z);
	if (right) {
		COLOR = vec4(sv_tau(p, vec3(0.0, 1.0, 0.0), 100.0), 0.0, 0.0, 1.0);
	} else {
		float L = sv_reach;
		vec4 t;
		t.x = sv_tau(p, vec3(0.0, 1.0, 0.0), L);
		t.y = sv_tau(p, normalize(vec3(1.0, 0.7, 0.0)), L);
		t.z = sv_tau(p, normalize(vec3(-0.5, 0.7, 0.8660254)), L);
		t.w = sv_tau(p, normalize(vec3(-0.5, 0.7, -0.8660254)), L);
		COLOR = t;
	}
}
)";

void WeatherMap3D::set_cloud_sky_vis(bool p_enabled) {
	cloud_sky_vis = p_enabled;
	if (!cloud_sky_vis) {
		_free_cloud_sky_vis();
	}
}

void WeatherMap3D::_free_cloud_sky_vis() {
	for (int i = 0; i < 2; i++) {
		if (sky_vis_viewports[i]) {
			sky_vis_viewports[i]->queue_free();
			sky_vis_viewports[i] = nullptr;
		}
		sky_vis_materials[i].unref();
	}
	sky_vis_baking = -1;
	sky_vis_ready = -1;
	Ref<WeatherSkyMaterial> sky = WeatherSkyMaterial::find_for(this);
	if (sky.is_valid()) {
		RS::get_singleton()->material_set_param(sky->get_rid(), "cloud_sky_vis_box", Vector4());
	}
}

void WeatherMap3D::_update_cloud_sky_vis(double p_dt) {
	if (!cloud_sky_vis || active != this || !is_inside_tree()) {
		return;
	}
	Ref<WeatherSkyMaterial> sky = WeatherSkyMaterial::find_for(this);
	if (sky.is_null()) {
		return;
	}
	RenderingServer *rs = RS::get_singleton();
	const RID sky_rid = sky->get_rid();
	const int n = kSkyVisResolution;
	sky_vis_timer += p_dt;
	// A bake is drawn with the frame after it was set up; a frame later it is in the texture whatever the order.
	if (sky_vis_baking >= 0 && Engine::get_singleton()->get_frames_drawn() >= sky_vis_frame + 2) {
		sky_vis_ready = sky_vis_baking;
		sky_vis_baking = -1;
	}
	if (sky_vis_baking < 0 && (sky_vis_ready < 0 || sky_vis_timer >= cloud_shadow_interval)) {
		sky_vis_timer = 0.0;
		const int k = sky_vis_ready == 0 ? 1 : 0;
		if (!sky_vis_viewports[k]) {
			Ref<Shader> shader;
			shader.instantiate();
			shader->set_code(String(SKY_VIS_HEAD) + String(WeatherClouds::GLSL) + String(SKY_VIS_BODY));
			sky_vis_materials[k].instantiate();
			sky_vis_materials[k]->set_shader(shader);
			SubViewport *vp = memnew(SubViewport);
			vp->set_name(vformat("CloudSkyVis%d", k));
			vp->set_size(Size2i(n * 8, n * 8)); // 4 level pairs across (2n each), 8 down
			vp->set_disable_3d(true);
			vp->set_transparent_background(true);
			vp->set_use_hdr_2d(true);
			vp->set_update_mode(SubViewport::UPDATE_DISABLED);
			ColorRect *rect = memnew(ColorRect);
			rect->set_size(Size2(n * 8, n * 8));
			rect->set_material(sky_vis_materials[k]);
			vp->add_child(rect);
			add_child(vp, false, INTERNAL_MODE_BACK);
			sky_vis_viewports[k] = vp;
		}
		// The sky's cloud uniforms, as they stand this frame (the shafts copy them the same way).
		List<PropertyInfo> params;
		sky_vis_materials[k]->get_shader()->get_shader_uniform_list(&params);
		const RID own = sky_vis_materials[k]->get_rid();
		for (const PropertyInfo &pi : params) {
			if (pi.name.begins_with("sv_")) {
				continue;
			}
			const Variant v = rs->material_get_param(sky_rid, pi.name);
			if (v.get_type() != Variant::NIL) {
				rs->material_set_param(own, pi.name, v);
			}
		}
		const WeatherClouds::State st = _cloud_state();
		const Vector3 c = _follow_position();
		const Vector2 corner = (Vector2(Math::floor(c.x / kSkyVisTexel), Math::floor(c.z / kSkyVisTexel)) - Vector2(n / 2, n / 2)) * kSkyVisTexel;
		// From under the lowest base (the bases sag, and fractus hang up to 450 m under them in humid air) to the top.
		const float y0 = st.base_min - (st.scud > 0.0f ? 460.0f : 60.0f);
		const float dy = (MAX(st.top_max, y0 + 100.0f) - y0) / kSkyVisLevels;
		const Vector2 drift = rs->material_get_param(sky_rid, "cloud_drift");
		const Variant reach = rs->material_get_param(sky_rid, "cloud_sky_occlusion_reach");
		rs->material_set_param(own, "sv_bake_box", Vector4(corner.x, corner.y, kSkyVisTexel, float(n)));
		rs->material_set_param(own, "sv_bake_y", Vector2(y0, dy));
		rs->material_set_param(own, "sv_reach", reach.get_type() == Variant::NIL ? 250.0f : float(reach));
		sky_vis_box[k] = Vector4(corner.x, corner.y, kSkyVisTexel, 1.0f);
		sky_vis_y[k] = Vector4(y0, dy, drift.x, drift.y);
		sky_vis_viewports[k]->set_update_mode(SubViewport::UPDATE_ONCE);
		sky_vis_baking = k;
		sky_vis_frame = Engine::get_singleton()->get_frames_drawn();
	}
	if (sky_vis_ready >= 0) {
		rs->material_set_param(sky_rid, "cloud_sky_vis", sky_vis_viewports[sky_vis_ready]->get_texture()->get_rid());
		rs->material_set_param(sky_rid, "cloud_sky_vis_box", sky_vis_box[sky_vis_ready]);
		rs->material_set_param(sky_rid, "cloud_sky_vis_y", sky_vis_y[sky_vis_ready]);
	} else {
		rs->material_set_param(sky_rid, "cloud_sky_vis_box", Vector4());
	}
}
