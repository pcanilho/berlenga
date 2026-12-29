/**************************************************************************/
/*  weather_sky_view.cpp                                                  */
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

// The sky-view table (docs/ideas/clouds.md, "the air from a sky-view table"; Hillaire 2020, section 5.3): the air
// past the 60 km where the clouds' shadow draws shafts, marched once a frame for every direction into a small
// latitude and longitude table about the camera, which the sky's air pass reads after marching only the shafts'
// stretch itself. Every shaft stays per pixel; what the table holds is the far air (the shadow there is already the
// cover's mean) and the far ground. The bake is a canvas shader running the sky's own atmosphere functions with the
// sky's uniforms copied over. It also bakes the mean sky light over a cloud (ambient_top), three marches the
// cloud pass made for every pixel. Only skies SkyClock drives (their lights are uniforms the bake can copy).

#include "weather_map_3d.h"
#include "weather_sky_material.h"

#include "atmosphere.h"

#include "core/object/callable_mp.h"
#include "scene/3d/camera_3d.h"
#include "scene/resources/environment.h"
#include "scene/resources/sky.h"
#include "scene/gui/color_rect.h"
#include "scene/main/viewport.h"
#include "servers/rendering/rendering_server.h"

static const char *SKY_VIEW_HEAD = R"(
shader_type canvas_item;
render_mode unshaded, blend_disabled;

uniform vec3 sv_cam = vec3(0.0, 2.0, 0.0); // the camera: x, height above the ground, z (m)
uniform vec3 sv_l0 = vec3(0.0, 1.0, 0.0);
uniform vec3 sv_e0 = vec3(0.0);
uniform vec3 sv_l1 = vec3(0.0, -1.0, 0.0);
uniform vec3 sv_e1 = vec3(0.0);
uniform float sv_scale = 1.0; // the light is stored times this (half floats)
uniform int atmo_steps = 32;
uniform int atmo_cloud_shadow_steps = 48;
)";

static const char *SKY_VIEW_BODY = R"(
void fragment() {
	vec2 px = floor(FRAGCOORD.xy);
	if (px.y >= 256.0) {
		// The mean sky light over a cloud: the cloud pass's ambient_top before cloud_brightness.
		vec3 l0 = sv_l0;
		vec2 sun_h = normalize(l0.xz + vec2(1e-4, 0.0));
		sun_h = vec2(0.866 * sun_h.x - 0.5 * sun_h.y, 0.5 * sun_h.x + 0.866 * sun_h.y);
		vec3 d_to = vec3(sun_h.x * 0.866, 0.5, sun_h.y * 0.866);
		vec3 d_away = vec3(-d_to.x, 0.5, -d_to.z);
		vec3 t_up;
		vec3 a = 0.4 * atmo_scatter(cloud_base_height, vec3(0.0, 1.0, 0.0), sv_l0, sv_e0, sv_l1, sv_e1, 1e12, 8, 0.5, 0, sv_cam.xz, 0.0, 0.0, t_up).rgb
				+ 0.3 * atmo_scatter(cloud_base_height, d_to, sv_l0, sv_e0, sv_l1, sv_e1, 1e12, 6, 0.5, 0, sv_cam.xz, 0.0, 0.0, t_up).rgb
				+ 0.3 * atmo_scatter(cloud_base_height, d_away, sv_l0, sv_e0, sv_l1, sv_e1, 1e12, 6, 0.5, 0, sv_cam.xz, 0.0, 0.0, t_up).rgb;
		COLOR = vec4(a * sv_scale, 1.0);
	} else {
		// No early return: canvas fragment() functions may not return (the shader then failed to compile).
		bool trans = px.y >= ATMO_LUT_H;
		vec2 uv = (vec2(px.x, px.y - (trans ? ATMO_LUT_H : 0.0)) + 0.5) / vec2(ATMO_LUT_W, ATMO_LUT_H);
		vec3 rd = atmo_view_lut_dir(uv, sv_cam.y);
		vec3 t;
		bool far_part;
		vec3 l = atmo_scatter_part(sv_cam.y, rd, sv_l0, sv_e0, sv_l1, sv_e1, 1e12, atmo_steps, 0.3, atmo_cloud_shadow_steps, sv_cam.xz, atmo_aerosol.w, 2.0 * PI / ATMO_LUT_W, 2, t, far_part).rgb;
		COLOR = trans ? vec4(t, 1.0) : vec4(l * sv_scale, 1.0);
	}
}
)";

bool WeatherMap3D::_table_material_ready(Ref<ShaderMaterial> &r_material, Ref<ShaderReplacement> &r_compile, std::initializer_list<const char *> p_code) {
	if (r_material.is_null()) {
		String code;
		for (const char *part : p_code) {
			code += String(part);
		}
		r_material.instantiate();
		Ref<Shader> shader;
		shader.instantiate();
		if (ShaderReplacement::is_wanted()) {
			r_compile.instantiate();
			r_compile->add(shader, RID(), code);
			r_compile->start(callable_mp(r_material.ptr(), &ShaderMaterial::set_shader).bind(shader));
		} else {
			shader->set_code(code);
			r_material->set_shader(shader);
		}
	}
	return r_material->get_shader().is_valid();
}

void WeatherMap3D::set_sky_view_table(bool p_enabled) {
	sky_view_table = p_enabled;
	if (!sky_view_table) {
		_free_sky_view_table();
	}
}

void WeatherMap3D::_free_sky_view_table() {
	if (sky_view_viewport) {
		sky_view_viewport->queue_free();
		sky_view_viewport = nullptr;
	}
	sky_view_compile.unref();
	sky_view_material.unref();
	Ref<WeatherSkyMaterial> sky = WeatherSkyMaterial::find_for(this);
	if (sky.is_valid()) {
		RS::get_singleton()->material_set_param(sky->get_rid(), "atmo_view_lut_info", Vector4(0.0f, 1.0f, 0.0f, 0.0f));
	}
}

void WeatherMap3D::_update_sky_view_table() {
	if (!sky_view_table || active != this || !is_inside_tree()) {
		return;
	}
	Ref<WeatherSkyMaterial> sky = WeatherSkyMaterial::find_for(this);
	if (sky.is_null()) {
		return;
	}
	RenderingServer *rs = RS::get_singleton();
	const RID sky_rid = sky->get_rid();
	const Camera3D *cam = get_viewport() ? get_viewport()->get_camera_3d() : nullptr;
	const bool driven = rs->material_get_param(sky_rid, "atmo_driven");
	if (!cam || !driven || sky->get_atmosphere_model() != WeatherSkyMaterial::ATMOSPHERE_SCATTERING) {
		if (sky_view_viewport) {
			sky_view_viewport->set_update_mode(SubViewport::UPDATE_DISABLED);
		}
		rs->material_set_param(sky_rid, "atmo_view_lut_info", Vector4(0.0f, 1.0f, 0.0f, 0.0f));
		return;
	}
	if (!_table_material_ready(sky_view_material, sky_view_compile, { SKY_VIEW_HEAD, WeatherClouds::GLSL, WeatherAtmosphere::GLSL, SKY_VIEW_BODY })) {
		return;
	}
	const int w = 256;
	const int h = 257; // 128 rows of light, 128 of transmittance, one for ambient_top
	if (!sky_view_viewport) {
		_sky_param_names(sky_view_material, { "sv_" }, sky_view_params);
		SubViewport *vp = memnew(SubViewport);
		vp->set_name("SkyViewTable");
		vp->set_size(Size2i(w, h));
		vp->set_disable_3d(true);
		vp->set_transparent_background(true);
		vp->set_use_hdr_2d(true);
		ColorRect *rect = memnew(ColorRect);
		rect->set_size(Size2(w, h));
		rect->set_material(sky_view_material);
		vp->add_child(rect);
		add_child(vp, false, INTERNAL_MODE_BACK);
		sky_view_viewport = vp;
	}
	sky_view_viewport->set_update_mode(SubViewport::UPDATE_ALWAYS);
	// The sky's uniforms as they stand this frame (the shafts and the voxels copy them the same way).
	const RID own = sky_view_material->get_rid();
	_copy_sky_params(sky_rid, own, sky_view_params);
	const Vector3 e0 = rs->material_get_param(sky_rid, "atmo_sun_irradiance");
	const Vector3 e1 = rs->material_get_param(sky_rid, "atmo_moon_irradiance");
	const Vector3 l0 = Vector3(rs->material_get_param(sky_rid, "atmo_sun_direction")).normalized();
	const Vector3 l1 = Vector3(rs->material_get_param(sky_rid, "atmo_moon_direction")).normalized();
	// The scattered light is at most of the order of the irradiance: stored relative to it, in half floats' range at
	// noon and at night alike.
	const float e_max = MAX(MAX(MAX(e0.x, e0.y), e0.z) + MAX(MAX(e1.x, e1.y), e1.z), 1e-12f);
	const Vector3 c = cam->get_global_position();
	const float cam_h = MAX(c.y, 1.0f);
	rs->material_set_param(own, "sv_cam", Vector3(c.x, cam_h, c.z));
	rs->material_set_param(own, "sv_l0", l0);
	rs->material_set_param(own, "sv_e0", e0);
	rs->material_set_param(own, "sv_l1", l1);
	rs->material_set_param(own, "sv_e1", e1);
	rs->material_set_param(own, "sv_scale", 1.0f / e_max);
	rs->material_set_param(sky_rid, "atmo_view_lut", sky_view_viewport->get_texture()->get_rid());
	rs->material_set_param(sky_rid, "atmo_view_lut_info", Vector4(1.0f, e_max, cam_h, 0.0f));
}

// The clouds' motion, to the sky and to its half-res reprojection (RenderingServer.sky_set_reprojection_layer: the drift,
// and the height the bases and lower bodies are seen at) in the same frame, so the pixels between samples keep up with
// the clouds.
void WeatherMap3D::_update_sky_reprojection_layer() {
	if (active != this || !is_inside_tree()) {
		return;
	}
	Ref<WeatherSkyMaterial> sky = WeatherSkyMaterial::find_for(this);
	Ref<Environment> env = WeatherSkyMaterial::find_environment(this);
	if (sky.is_null() || env.is_null() || env->get_sky().is_null()) {
		return;
	}
	const WeatherClouds::State st = _cloud_state();
	sky->set_cloud_motion(st);
	const float height = st.base_min + 0.3f * MAX(st.top_max - st.base_min, 0.0f);
	RS::get_singleton()->sky_set_reprojection_layer(env->get_sky()->get_rid(), Vector3(st.drift.x, 0.0f, st.drift.y), MAX(height, 1.0f));
}
