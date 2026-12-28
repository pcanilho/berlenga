/**************************************************************************/
/*  physx_waterfalls_3d.cpp                                               */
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

#include "physx_waterfalls_3d.h"

#include "physx_river_3d.h"
#include "physx_water_mist_3d.h"
#include "water_drop_range.h"

#include "core/config/engine.h"
#include "core/object/class_db.h"
#include "core/templates/local_vector.h"
#include "scene/3d/gpu_particles_3d.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/3d/primitive_meshes.h"
#include "scene/resources/curve_texture.h"
#include "scene/resources/gradient_texture.h"
#include "scene/resources/mesh.h"
#include "scene/resources/particle_process_material.h"
#include "scene/resources/shader.h"

#include "modules/modules_enabled.gen.h" // For weather.
#include "modules/world/world_contracts.h"

namespace {
constexpr float GRAVITY = 9.81f;

// Centripetal Catmull-Rom (alpha 0.5) through 2D points, 8 pieces per span, so a face sampled every few metres
// bends smoothly instead of in polyline corners.
PackedVector2Array smooth_profile(const PackedVector2Array &p_pts) {
	const int n = p_pts.size();
	if (n < 3) {
		return p_pts;
	}
	PackedVector2Array out;
	auto knot = [](float t, const Vector2 &a, const Vector2 &b) {
		return t + Math::sqrt(MAX(a.distance_to(b), 1e-4f));
	};
	for (int i = 0; i + 1 < n; i++) {
		const Vector2 p0 = p_pts[MAX(i - 1, 0)];
		const Vector2 p1 = p_pts[i];
		const Vector2 p2 = p_pts[i + 1];
		const Vector2 p3 = p_pts[MIN(i + 2, n - 1)];
		const float t0 = 0.0f;
		const float t1 = knot(t0, p0, p1);
		const float t2 = knot(t1, p1, p2);
		const float t3 = knot(t2, p2, p3);
		for (int k = 0; k < 8; k++) {
			const float t = Math::lerp(t1, t2, k / 8.0f);
			const Vector2 a1 = p0 * ((t1 - t) / (t1 - t0)) + p1 * ((t - t0) / (t1 - t0));
			const Vector2 a2 = p1 * ((t2 - t) / (t2 - t1)) + p2 * ((t - t1) / (t2 - t1));
			const Vector2 a3 = p2 * ((t3 - t) / (t3 - t2)) + p3 * ((t - t2) / (t3 - t2));
			const Vector2 b1 = a1 * ((t2 - t) / (t2 - t0)) + a2 * ((t - t0) / (t2 - t0));
			const Vector2 b2 = a2 * ((t3 - t) / (t3 - t1)) + a3 * ((t - t1) / (t3 - t1));
			out.push_back(b1 * ((t2 - t) / (t2 - t1)) + b2 * ((t - t1) / (t2 - t1)));
		}
	}
	out.push_back(p_pts[n - 1]);
	return out;
}

// The point at arc length fraction p_f of a 2D polyline.
Vector2 at_fraction(const PackedVector2Array &p_pts, const PackedFloat32Array &p_arc, float p_f) {
	const int n = p_pts.size();
	const float target = p_f * p_arc[n - 1];
	int lo = 0;
	int hi = n - 1;
	while (hi - lo > 1) {
		const int mid = (lo + hi) / 2;
		if (p_arc[mid] <= target) {
			lo = mid;
		} else {
			hi = mid;
		}
	}
	const float span = p_arc[hi] - p_arc[lo];
	return p_pts[lo].lerp(p_pts[hi], span > 1e-6f ? (target - p_arc[lo]) / span : 0.0f);
}

GPUParticles3D *make_spray(const Transform3D &p_xf, float p_speed, float p_width, float p_power) {
	GPUParticles3D *spray = memnew(GPUParticles3D);
	spray->set_name("FallSpray");
	spray->set_transform(p_xf);
	spray->set_amount(CLAMP((int)(p_power / 100.0f), 64, 4096));
	const float rise = 0.35f * p_speed;
	spray->set_lifetime(MAX(0.6f, 2.0f * rise / GRAVITY));
	spray->set_pre_process_time(2.0);
	spray->set_visibility_aabb(AABB(Vector3(-p_width - 4.0f, -1.0f, -6.0f), Vector3(2.0f * p_width + 8.0f, rise * rise / GRAVITY + 3.0f, 12.0f)));
	Ref<ParticleProcessMaterial> pm;
	pm.instantiate();
	pm->set_emission_shape(ParticleProcessMaterial::EMISSION_SHAPE_BOX);
	pm->set_emission_box_extents(Vector3(0.5f * p_width, 0.1f, 0.3f));
	pm->set_direction(Vector3(0, 1, -0.35f));
	pm->set_spread(40.0f);
	pm->set_param_min(ParticleProcessMaterial::PARAM_INITIAL_LINEAR_VELOCITY, 0.4f * rise);
	pm->set_param_max(ParticleProcessMaterial::PARAM_INITIAL_LINEAR_VELOCITY, rise);
	pm->set_gravity(Vector3(0, -GRAVITY, 0));
	pm->set_param_min(ParticleProcessMaterial::PARAM_DAMPING, 0.5f);
	pm->set_param_max(ParticleProcessMaterial::PARAM_DAMPING, 1.5f);
	pm->set_param_min(ParticleProcessMaterial::PARAM_SCALE, 0.02f);
	pm->set_param_max(ParticleProcessMaterial::PARAM_SCALE, 0.06f);
	spray->set_process_material(pm);
	Ref<SphereMesh> drop;
	drop.instantiate();
	drop->set_radius(0.5f);
	drop->set_height(1.0f);
	drop->set_radial_segments(6);
	drop->set_rings(3);
	Ref<StandardMaterial3D> dm;
	dm.instantiate();
	dm->set_albedo(Color(0.95f, 0.97f, 1.0f));
	dm->set_roughness(0.25f);
	drop->set_material(dm);
	spray->set_draw_pass_mesh(0, drop);
	const float range = WaterDropRange::end(spray->get_amount(), 0.06f); // The largest drops, by PARAM_SCALE.
	spray->set_visibility_range_end(range);
	spray->set_visibility_range_end_margin(0.05f * range);
	return spray;
}

// The cloud of fine spray over an impact: soft camera-facing puffs that rise a little, spread and fade (the
// drops alone read as dots from a few metres; the white haze around a splash is what the eye takes as spray).
GPUParticles3D *make_spray_puffs(const Transform3D &p_xf, float p_speed, float p_width, float p_power) {
	GPUParticles3D *puffs = memnew(GPUParticles3D);
	puffs->set_name("FallSprayPuffs");
	puffs->set_transform(p_xf);
	puffs->set_amount(CLAMP((int)(p_power / 200.0f), 24, 512));
	puffs->set_lifetime(1.6);
	puffs->set_pre_process_time(2.0);
	const float size = CLAMP(0.4f * p_speed, 0.8f, 2.5f); // m across when grown
	puffs->set_visibility_aabb(AABB(Vector3(-p_width - 4.0f, -2.0f, -6.0f), Vector3(2.0f * p_width + 8.0f, 8.0f, 12.0f)));
	Ref<ParticleProcessMaterial> pm;
	pm.instantiate();
	pm->set_emission_shape(ParticleProcessMaterial::EMISSION_SHAPE_BOX);
	pm->set_emission_box_extents(Vector3(0.5f * p_width, 0.1f, 0.3f));
	pm->set_direction(Vector3(0, 1, -0.5f));
	pm->set_spread(60.0f);
	pm->set_param_min(ParticleProcessMaterial::PARAM_INITIAL_LINEAR_VELOCITY, 0.1f * p_speed);
	pm->set_param_max(ParticleProcessMaterial::PARAM_INITIAL_LINEAR_VELOCITY, 0.25f * p_speed);
	pm->set_gravity(Vector3(0, -1.0f, 0)); // fine drops: held up by the air the fall drags along
	pm->set_param_min(ParticleProcessMaterial::PARAM_DAMPING, 2.0f);
	pm->set_param_max(ParticleProcessMaterial::PARAM_DAMPING, 4.0f);
	pm->set_param_min(ParticleProcessMaterial::PARAM_SCALE, 0.6f * size);
	pm->set_param_max(ParticleProcessMaterial::PARAM_SCALE, size);
	pm->set_param_min(ParticleProcessMaterial::PARAM_ANGLE, -180.0f);
	pm->set_param_max(ParticleProcessMaterial::PARAM_ANGLE, 180.0f);
	Ref<Curve> grow;
	grow.instantiate();
	grow->add_point(Vector2(0.0f, 0.4f));
	grow->add_point(Vector2(1.0f, 1.0f));
	Ref<CurveTexture> grow_tex;
	grow_tex.instantiate();
	grow_tex->set_curve(grow);
	pm->set_param_texture(ParticleProcessMaterial::PARAM_SCALE, grow_tex);
	Ref<Gradient> fade;
	fade.instantiate();
	fade->set_offset(0, 0.0f);
	fade->set_color(0, Color(1, 1, 1, 0.0f));
	fade->set_offset(1, 1.0f);
	fade->set_color(1, Color(1, 1, 1, 0.0f));
	fade->add_point(0.15f, Color(1, 1, 1, 0.45f));
	Ref<GradientTexture1D> fade_tex;
	fade_tex.instantiate();
	fade_tex->set_gradient(fade);
	pm->set_color_ramp(fade_tex);
	puffs->set_process_material(pm);
	// A soft round blot facing the camera (the particle billboard of BaseMaterial3D), its falloff computed rather
	// than read from a texture; fine spray lets light through, so it is lit from behind as well (BACKLIGHT).
	Ref<QuadMesh> quad;
	quad.instantiate();
	Ref<Shader> sh;
	sh.instantiate();
	sh->set_code(R"(
shader_type spatial;
render_mode blend_mix, depth_draw_never, cull_disabled, specular_disabled, billboard_particles;
uniform vec3 spray_color : source_color = vec3(0.93, 0.95, 0.97);
void fragment() {
	float r = length(UV * 2.0 - 1.0);
	float blot = 1.0 - smoothstep(0.15, 1.0, r);
	ALBEDO = spray_color;
	BACKLIGHT = spray_color * 0.6;
	ROUGHNESS = 1.0;
	ALPHA = blot * COLOR.a;
}
)");
	Ref<ShaderMaterial> qm;
	qm.instantiate();
	qm->set_shader(sh);
	qm->set_render_priority(1); // over the sheet it rises from (both are sorted as transparent)
	quad->set_material(qm);
	puffs->set_draw_pass_mesh(0, quad);
	return puffs;
}

// The film of water over the rock. A contact fall is a thin sheet that clings to the face, so it reads by its
// margins: where the film thins out the rock shows through darkened and glossy, and the water's edge wanders
// with the relief instead of running ruler-straight. Vertex data: COLOR.r = metres inside the water's edge
// (-1..1 m packed into 0..1), COLOR.g = aeration (0..0.9 packed into 0..1), COLOR.b = half the water's width / 4 m,
// COLOR.a = 1 on the rock, or half a free jet's unbroken share (the sheet of a plunge, fraying out past L_b);
// UV = (seconds of travel from the lip, metres across), UV2 = (speed m/s, metres down the face).
const char *CONTACT_SHADER_SRC = R"(
shader_type spatial;
#if defined(RT)
render_mode cull_back;
#else
render_mode blend_mix, cull_back, depth_draw_never;
#endif

uniform float water_time = 0.0;
uniform vec4 water_color : source_color = vec4(0.30, 0.40, 0.40, 0.35);
// Foam albedo: fresh dense whitecaps measure about 0.5, flat across the visible (Dierssen 2019, Front. Earth Sci.
// 7:14, stage A); sRGB 0.735 is linear 0.5 (docs/ideas/water-parameters.md).
uniform vec4 foam_color : source_color = vec4(0.735, 0.735, 0.735, 0.95);
// Wet rock beside the water: a darkening veil, nearly matte (damp rock: roughness 0.6).
uniform vec4 wet_color : source_color = vec4(0.02, 0.025, 0.03, 0.4);
uniform float wet_margin = 0.6;
uniform vec3 pathtraced_absorption = vec3(0.6, 0.14, 0.1);
// The water a ray crosses in the film (in and back out), for its tint under path tracing (m).
uniform float film_thickness = 0.1;
uniform float pathtraced_roughness : hint_range(0.0, 1.0) = 0.05;
uniform float streak_scale = 3.0;
uniform float streak_rate = 5.0;
// How far the edge wanders, as a share of the half-width (at most 1.5 m of half-width counts).
uniform float edge_wander = 0.45;

float f_hash(vec2 p) {
	vec3 p3 = fract(vec3(p.xyx) * 0.1031);
	p3 += dot(p3, p3.yzx + 33.33);
	return fract((p3.x + p3.y) * p3.z);
}

float f_noise(vec2 p) {
	vec2 i = floor(p);
	vec2 f = fract(p);
	vec2 u = f * f * (3.0 - 2.0 * f);
	return mix(mix(f_hash(i), f_hash(i + vec2(1.0, 0.0)), u.x),
			mix(f_hash(i + vec2(0.0, 1.0)), f_hash(i + vec2(1.0, 1.0)), u.x), u.y);
}

varying float v_sky_spec;

void vertex() {
	v_sky_spec = CUSTOM0.r;
}

void fragment() {
	float edge_m = COLOR.r * 2.0 - 1.0;
	float aeration = COLOR.g;
	float half_w = min(COLOR.b * 4.0, 1.5);
	float down = UV2.y;
	// The margin wanders with the relief: slow swings over metres and small fingers, fixed to the rock (the
	// film follows the same grooves all the time), each side on its own pattern.
	// Slowly varying across too, so the two sides wander apart (no switch line to show).
	float wander = (f_noise(vec2(down * 0.35, UV.y * 0.25)) - 0.5) * 2.0;
	wander += 0.4 * (f_noise(vec2(down * 1.7 + 5.0, UV.y * 0.6 + 3.0)) - 0.5) * 2.0;
	float e = edge_m + wander * edge_wander * half_w;
	// Streaks ride the water.
	vec2 p = vec2(UV.y * streak_scale, (UV.x - water_time) * streak_rate);
	float streak = 0.55 * f_noise(p * vec2(1.0, 0.35)) + 0.3 * f_noise(p * vec2(2.3, 0.9) + 7.0) + 0.15 * f_noise(p * vec2(5.1, 2.4) - 3.0);
	// Thin film near the margin: less white, more see-through.
	float film = smoothstep(0.0, 0.5 * max(half_w, 0.2), e);
	float foam = smoothstep(0.15, 0.85, aeration * mix(0.55, 1.0, film) + (streak - 0.5) * 0.9);
	float water = smoothstep(-0.03, 0.12, e);
	// A free jet comes apart past its break-up length: holes that ride the flow open as its unbroken share falls,
	// leaving tongues and clumps (the falling clumps below take over). No wet rock beside it: it is in the air.
	// COLOR.a: a jet's unbroken share in 0..0.5; on rock, 0.75..1 carries the share of the face the flow covers.
	bool free_jet = COLOR.a < 0.625;
	float jet_cover = free_jet ? COLOR.a * 2.0 : 1.0;
	float tongues = 0.65 * f_noise(p * vec2(0.6, 0.22) + 23.0) + 0.35 * f_noise(p * vec2(1.7, 0.6) - 9.0);
	water *= smoothstep(tongues - 0.1, tongues + 0.1, jet_cover * 1.25 - 0.12);
	// A thin flow over stepped rock falls ledge to ledge as threads (nappe flow) and leaves wet rock between them.
	// The threads keep to the rock's grooves, so the pattern is fixed to the face, long down it and narrow across.
	float flow_cover = free_jet ? 1.0 : clamp((COLOR.a - 0.75) * 4.0, 0.0, 1.0);
	float threads = 0.6 * f_noise(vec2(UV.y * 1.4 + 41.0, down * 0.15)) + 0.4 * f_noise(vec2(UV.y * 3.9 - 17.0, down * 0.45));
	// The noise sits mostly within 0.2..0.8, so this threshold leaves about flow_cover of the face under water.
	water *= smoothstep(threads - 0.06, threads + 0.06, 0.2 + 0.68 * flow_cover);
	// Wet rock: splash and seep reach out in patches, not as an even band.
	float seep = f_noise(vec2(down * 1.1, UV.y * 1.9)) * 0.6 + f_noise(vec2(down * 4.3, UV.y * 5.7)) * 0.4;
	// A soft edge: damp rock fades out over half a metre (a hard edge drew the noise as a saw-tooth fringe).
	float wet = smoothstep(-0.2, 0.45, e + wet_margin * (seep * 1.2 - 0.2));
	// Nothing on the outermost column (the mesh's rim, whose normal has one neighbour only).
	wet *= smoothstep(-wet_margin, -wet_margin + 0.2, edge_m);
	wet = free_jet ? 0.0 : wet;
	// Fine texture of the white water: lumps and thin spots that move with it.
	float lumps = f_noise(p * vec2(2.0, 1.4) + 11.0) * 0.6 + f_noise(p * vec2(6.0, 4.0) - 5.0) * 0.4;
#if defined(RT)
	float cover = water > 0.5 ? 1.0 : wet * wet_color.a;
	ALBEDO = water > 0.5 ? mix(vec3(1.0), foam_color.rgb * (0.82 + 0.18 * lumps), foam) : wet_color.rgb;
	ROUGHNESS = water > 0.5 ? mix(pathtraced_roughness, 0.8, foam) : 0.6;
	SPECULAR = 0.5;
	METALLIC = 0.0;
	// A thin film (thin-walled transmission): straight through, tinted by a few centimetres of water. The sheet is
	// one surface with gaps (threads, tongues, wet rock), so as the boundary of a medium (IOR and ABSORPTION) a path
	// that went in through the water and came back out through a gap never left it, and every later segment, out to
	// the sky, was absorbed as if under water: the sheet went near black wherever the sky lit it more than the sun.
	TRANSMISSION = water > 0.5 ? 1.0 - foam : 0.0;
	ALBEDO *= water > 0.5 ? mix(exp(-pathtraced_absorption * film_thickness), vec3(1.0), foam) : vec3(1.0);
	// Stochastic transparency (Enderton et al. 2010), as the falling clumps: each texel is the sheet or nothing,
	// with the cover as the chance, so the sheet is traced as an opaque surface (lit by bounces and the sky like
	// the rock) rather than as a blended layer.
	ALPHA = f_hash(floor(vec2(UV.y, UV2.y) * 40.0)) < cover ? 1.0 : 0.0;
	ALPHA_SCISSOR_THRESHOLD = 0.5;
#else
	// Clear water a few millimetres deep over rock shows the rock darkened (the water fills its pores and cuts the
	// diffuse reflection, Lekner and Dorf 1988), not a pale water colour: blended over the rock, water_color's
	// albedo drew a light fringe along the margins. Its tint stays, at the wet rock's darkness.
	vec3 clear_rgb = water_color.rgb * (dot(wet_color.rgb, vec3(1.0 / 3.0)) / max(dot(water_color.rgb, vec3(1.0 / 3.0)), 1e-3));
	vec3 water_rgb = mix(clear_rgb, foam_color.rgb * (0.82 + 0.18 * lumps), foam);
	float water_a = mix(max(water_color.a, wet_color.a), foam_color.a * mix(0.55, 1.0, smoothstep(0.25, 0.6, lumps)), foam) * mix(0.6, 1.0, film);
	ALBEDO = mix(wet_color.rgb, water_rgb, water);
	// A film a few millimetres thick over rough rock is not a mirror: its gloss broadens toward the margins (a sharp
	// sun glint there drew a bright seam along the edge).
	// Damp rock beside the water is darkened but stays nearly matte: its pores hold the water and no film lies on
	// top, so it has no sheen of its own (Lekner and Dorf 1988). A glossy margin caught the sun as a pale band.
	ROUGHNESS = mix(0.6, mix(mix(0.45, pathtraced_roughness + 0.1, film), 0.85, foam), water);
	// The raster reflection reads the sky probe, which knows nothing of the gully's walls: scale the film's reflectance
	// by the sky its horizons leave open (F0 and the grazing term follow SPECULAR squared). Path tracing traces the
	// walls itself.
	SPECULAR = 0.5 * sqrt(clamp(v_sky_spec, 0.0, 1.0));
	METALLIC = 0.0;
	ALPHA = max(water * water_a, wet * wet_color.a);
#endif
}
)";
} // namespace

// Self-aeration on a steep chute. The turbulent boundary layer grows from the lip and reaches the surface at the
// inception point, L_i / k_s = 13.6 (sin a)^0.0796 F*^0.713, F* = q / sqrt(g sin a k_s^3) (Wood, Ackers and
// Loveless 1983; Chanson 1993). Below it the flow draws in air towards C_e = 0.9 sin a (Chanson 1993, smooth
// chutes up to about 75 degrees; capped at 0.9 for steeper faces).
float PhysXWaterfalls3D::inception_length(float p_q, float p_sin_slope, float p_ks) {
	const float s = CLAMP(p_sin_slope, 0.05f, 1.0f);
	const float ks = MAX(p_ks, 1e-3f);
	const float f_star = MAX(p_q, 1e-5f) / Math::sqrt(GRAVITY * s * ks * ks * ks);
	return 13.6f * ks * Math::pow(s, 0.0796f) * Math::pow(f_star, 0.713f);
}

float PhysXWaterfalls3D::equilibrium_air(float p_sin_slope) {
	return MIN(0.9f * CLAMP(p_sin_slope, 0.0f, 1.0f), 0.9f);
}

void PhysXWaterfalls3D::_build_face(const Dictionary &p_fall, Object *p_source) {
	Face face;
	face.id = p_fall.get("id", String());
	face.type = p_fall.get("type", String());
	face.top = p_fall.get("top", Vector3());
	face.foot = p_fall.get("bottom", Vector3());
	face.height = p_fall.get("height", 0.0f);
	face.discharge = p_fall.get("discharge", 0.0f);
	face.width = p_fall.get("lip_width", p_fall.get("width", 2.0f));
	face.impact_speed = p_fall.get("impact_speed", 0.0f);
	Vector3 dir = p_fall.get("direction", Vector3(0, 0, 1));
	dir.y = 0.0f;
	dir = dir.length_squared() > 1e-8f ? dir.normalized() : Vector3(0, 0, 1);
	face.direction = dir;
	const Vector3 across(-dir.z, 0.0f, dir.x);
	const PackedVector3Array lip = p_fall.get("lip_points", PackedVector3Array());
	const PackedFloat32Array share = p_fall.get("lip_share", PackedFloat32Array());
	const Array profiles = p_fall.get("face_profiles", Array());
	if (lip.size() < 2 || share.size() != lip.size() || profiles.size() != 3 || face.discharge <= 0.0f) {
		return;
	}
	if (_water_level(face.top, p_source) > face.top.y + 0.5f) {
		return; // under a lake or the sea: no fall to see
	}
	const float lw = MAX(face.width, 1.0f);
	const float spacing = lw / (lip.size() - 1);
	// The wet part of the lip: the brink points no higher than the water over the lowest one (a gorge's lip line
	// runs up its walls). Their shares come from the record, or from the water depth over each.
	int lowest = 0;
	for (int c = 1; c < lip.size(); c++) {
		if (lip[c].y < lip[lowest].y) {
			lowest = c;
		}
	}
	const float yc = Math::pow(face.discharge / lw, 2.0f / 3.0f) / Math::pow(GRAVITY, 1.0f / 3.0f);
	const float surface = lip[lowest].y + MAX(1.5f * yc, 0.25f);
	int c0 = lowest;
	int c1 = lowest;
	while (c0 > 0 && lip[c0 - 1].y <= surface) {
		c0--;
	}
	while (c1 < lip.size() - 1 && lip[c1 + 1].y <= surface) {
		c1++;
	}
	// At least two columns: a dry neighbour carries a thin edge.
	if (c1 == c0) {
		if (c1 < lip.size() - 1) {
			c1++;
		} else {
			c0--;
		}
	}
	const int cols = c1 - c0 + 1;
	PackedFloat32Array wet_share;
	float total = 0.0f;
	for (int c = c0; c <= c1; c++) {
		const float sh = MAX(share[c], 0.0f) * Math::pow(MAX(float(surface - lip[c].y), 0.01f), 5.0f / 3.0f);
		wet_share.push_back(sh);
		total += sh;
	}
	// The water's own width: the wetted lip, narrowed for a small flow (steep mountain channels run about
	// 4 sqrt(Q) m wide, Q in m3/s), centred on where the shares put the water. Across it the discharge per metre
	// follows a parabola, deepest in the middle, so the white sheet thins out to its margins; past them a band of
	// wet rock (wet_margin) carries no water.
	float centre = 0.0f;
	for (int c = 0; c < cols; c++) {
		wet_share.set(c, total > 0.0f ? wet_share[c] / total : 1.0f / cols);
		centre += wet_share[c] * (float(c0 + c) / (lip.size() - 1) - 0.5f) * lw;
	}
	const float wet_span = spacing * (cols - 1);
	const float width = CLAMP(4.0f * Math::sqrt(face.discharge), 0.6f, MAX(wet_span, 0.6f));
	centre = CLAMP(centre, (float(c0) / (lip.size() - 1) - 0.5f) * lw + 0.5f * width, MAX((float(c1) / (lip.size() - 1) - 0.5f) * lw - 0.5f * width, (float(c0) / (lip.size() - 1) - 0.5f) * lw + 0.5f * width));
	if (wet_span < width) {
		centre = (float(c0 + c1) * 0.5f / (lip.size() - 1) - 0.5f) * lw;
	}
	face.width = width;
	const float margin = MAX(wet_margin, 0.0f);
	const float col_step = CLAMP((width + 2.0f * margin) / 8.0f, 0.15f, 0.4f);
	const int vcols = CLAMP((int)Math::ceil((width + 2.0f * margin) / col_step) + 1, 4, 96);
	// A point on the lip polyline at an offset across it (linear between the record's points, extended past them).
	auto lip_at = [&](float p_offset) -> Vector3 {
		const float f = (p_offset / lw + 0.5f) * (lip.size() - 1);
		const int i = CLAMP((int)Math::floor(f), 0, lip.size() - 2);
		return lip[i].lerp(lip[i + 1], f - i);
	};
	LocalVector<float> offsets;
	LocalVector<float> col_q;
	LocalVector<float> col_edge;
	int main_col = 0;
	for (int k = 0; k < vcols; k++) {
		const float o = centre - 0.5f * width - margin + (width + 2.0f * margin) * k / (vcols - 1);
		const float u = (o - (centre - 0.5f * width)) / width;
		offsets.push_back(o);
		col_q.push_back(u > 0.0f && u < 1.0f ? 1.5f * face.discharge / width * (1.0f - (2.0f * u - 1.0f) * (2.0f * u - 1.0f)) : 0.0f);
		col_edge.push_back(MIN(o - (centre - 0.5f * width), (centre + 0.5f * width) - o)); // m inside the water (< 0 outside)
		if (Math::abs(o - centre) < Math::abs(offsets[main_col] - centre)) {
			main_col = k;
		}
	}
	// The line down the face under each column, as (run from the lip, height below it): the ground itself where
	// the source can be asked for heights (get_height), else between the record's three profiles (at -0.35, 0 and
	// +0.35 of the lip width). Cut a little past the foot and smoothed with a centripetal Catmull-Rom spline.
	const bool ask = p_source != nullptr && p_source->has_method("get_height");
	// A long free-falling drop handed to the rock (a plunge whose face leans into its jet) fans out down the face at
	// the jet's turbulence rate, a few per cent of its travel; the generator's own contact falls keep their width.
	const float spread_rate = ask ? float(p_fall.get("spread", 0.0f)) : 0.0f;
	auto lateral = [&](float p_offset, float p_s) {
		return (p_offset - centre) * spread_rate * p_s / MAX(0.5f * width, 0.5f);
	};
	float reach = 0.0f;
	for (int l = 0; l < 3; l++) {
		const PackedVector3Array prof = profiles[l];
		if (prof.size() < 2) {
			return;
		}
		reach = MAX(reach, prof[prof.size() - 1].x);
	}
	LocalVector<PackedVector2Array> lines;
	LocalVector<PackedFloat32Array> arcs;
	float longest = 0.0f;
	float sin_face = 1.0f;
	for (int c = 0; c < vcols; c++) {
		const Vector3 lip_c = lip_at(offsets[c]);
		PackedVector2Array pts;
		if (ask) {
			const int n = CLAMP((int)Math::ceil(reach / 0.25f), 2, 4096);
			float travel_s = 0.0f;
			for (int i = 0; i <= n; i++) {
				const float run = reach * i / n;
				const Vector3 q = Vector3(lip_c.x, 0.0f, lip_c.z) + dir * run + across * lateral(offsets[c], travel_s);
				const float y = float(p_source->call("get_height", q)) - face.top.y;
				if (i > 0) {
					travel_s += Vector2(run, y).distance_to(pts[pts.size() - 1]);
				}
				pts.push_back(Vector2(run, y));
				// The drop counts from this column's own brink (a lip line can cross ground below the record's top).
				if (y <= pts[0].y - face.height - 1.0f) {
					break;
				}
			}
		} else {
			const float f = CLAMP(offsets[c] / (0.35f * lw), -1.0f, 1.0f);
			const PackedVector3Array pa = profiles[f < 0.0f ? 0 : 1];
			const PackedVector3Array pb = profiles[f < 0.0f ? 1 : 2];
			const float w = f < 0.0f ? f + 1.0f : f;
			for (int i = 0; i < MIN(pa.size(), pb.size()); i++) {
				const Vector2 pt = Vector2(pa[i].x, pa[i].y).lerp(Vector2(pb[i].x, pb[i].y), w);
				pts.push_back(pt);
				if (pt.y <= -face.height - 1.0f) {
					break;
				}
			}
		}
		const PackedVector2Array line = pts.size() > 2 && !ask ? smooth_profile(pts) : pts;
		PackedFloat32Array arc;
		arc.push_back(0.0f);
		for (int i = 1; i < line.size(); i++) {
			arc.push_back(arc[i - 1] + line[i].distance_to(line[i - 1]));
		}
		if (line.size() < 2 || line[0].y - line[line.size() - 1].y < 0.5f * face.height) {
			return; // A line that stops short of the foot: no face to drape over.
		}
		longest = MAX(longest, arc[arc.size() - 1]);
		if (c == main_col) {
			sin_face = CLAMP(face.height / MAX(arc[arc.size() - 1], 1e-3f), 0.05f, 1.0f);
		}
		lines.push_back(line);
		arcs.push_back(arc);
	}
	const int rows = CLAMP((int)Math::ceil(longest / MAX(row_spacing, 0.25f)) + 1, 2, 1024);
	const Vector3 up(0, 1, 0);
	// The water arriving at the lip: off a run steep enough to be a river cascade (PhysXRiver3D's 0.08) it is
	// already white, and a chute keeps those bubbles (they rise out over metres, not in the second it takes to
	// reach the face), so the sheet starts aerated instead of clearing to a dark film between the white rapids
	// and the white face.
	float arriving_air = 0.0f;
	if (ask) {
		const Vector3 lc = lip_at(centre);
		const float rise = float(p_source->call("get_height", lc - dir * 8.0f)) - float(p_source->call("get_height", lc));
		if (Math::is_finite(rise) && rise / 8.0f > 0.08f) {
			arriving_air = equilibrium_air(rise / Vector2(8.0f, rise).length());
		}
	}
	for (int c = 0; c < vcols; c++) {
		Column col;
		// The speed and air of the thin margins follow the water a little way in (a margin column has no flow).
		col.q = MAX(col_q[c], 0.15f * face.discharge / width);
		col.edge = col_edge[c];
		const PackedVector2Array &line = lines[c];
		const PackedFloat32Array &arc = arcs[c];
		const float len = arc[arc.size() - 1];
		const Vector3 lip_c = lip_at(offsets[c]);
		const float v0 = Math::pow(GRAVITY * MAX(col.q, 1e-5f), 1.0f / 3.0f);
		const float li = arriving_air > 0.0f ? 0.0f : inception_length(col.q, sin_face, rock_roughness);
		float air = arriving_air;
		float travel = 0.0f;
		float prev_v = v0;
		Vector2 prev_p;
		for (int r = 0; r < rows; r++) {
			const float fr = float(r) / (rows - 1);
			const Vector2 p = at_fraction(line, arc, fr);
			// The bed's direction over about a metre either side (the line is sampled finer than that).
			const float span = MAX(1.0f / MAX(len, 1e-3f), 0.5f / rows);
			const Vector2 pn = at_fraction(line, arc, MIN(fr + span, 1.0f));
			const Vector2 pp = at_fraction(line, arc, MAX(fr - span, 0.0f));
			Vector2 t = pn - pp;
			t = t.length_squared() > 1e-10f ? t.normalized() : Vector2(0, -1);
			const float sin_a = CLAMP(-t.y, 0.02f, 1.0f);
			const float ds = r > 0 ? p.distance_to(prev_p) : 0.0f;
			// Speed: the sheet's momentum along the bed, gravity down the slope against Darcy-Weisbach friction on
			// the depth q / v (uniform equilibrium flow on chutes, Chanson 1993): dv/ds = (g sin a - f v^3 / 8q) / v.
			// It tends to the normal speed (8 g q sin a / f)^(1/3) within a few metres and slows on the flatter foot.
			float v = prev_v;
			if (r > 0) {
				const int sub = 8;
				const float h = ds / sub;
				for (int k = 0; k < sub; k++) {
					const float acc = GRAVITY * sin_a - friction_factor * v * v * v / (8.0f * MAX(col.q, 1e-5f));
					v = Math::sqrt(MAX(v * v + 2.0f * acc * h, 0.09f));
				}
			}
			if (r > 0) {
				travel += ds / MAX(0.5f * (v + prev_v), 0.1f);
			}
			// Air: none above the inception point, then towards C_e for the local slope.
			const float s_from_lip = fr * len;
			const float target = s_from_lip > li ? equilibrium_air(sin_a) : 0.0f;
			// The surface whitens within a metre or two of the inception point (the boundary layer breaks through
			// there). On a gentler step the bubbles take longer to rise out than they took to get in, so the water
			// stays white across a ledge instead of clearing in patches.
			air += (target - air) * (1.0f - Math::exp(-ds / (target > air ? 1.5f : 6.0f)));
			// Bulked thickness over the rock: the clear-water depth swelled by the air it carries.
			// (Spread thinner where it fans out.)
			const float fan = 1.0f + spread_rate * s_from_lip / MAX(0.5f * width, 0.5f);
			const float depth = col.edge > 0.0f ? MAX(col.q / fan / MAX(v, 0.1f), 0.003f) / (1.0f - MIN(air, 0.9f)) : 0.0f;
			const Vector2 n2 = Vector2(-t.y, t.x).y < 0.0f ? Vector2(t.y, -t.x) : Vector2(-t.y, t.x);
			const Vector3 base = Vector3(lip_c.x, face.top.y, lip_c.z) + dir * p.x + up * p.y + across * lateral(offsets[c], s_from_lip);
			const Vector3 nrm = (dir * n2.x + up * n2.y).normalized();
			// Clear of the ground mesh, whose triangles cut the chords of a steep face.
			Vector3 pt = base + nrm * (depth + 0.05f + 0.15f * sin_a);
			// Where the drawn rock stands off the heightfield (Landscape3D's cliff_relief ledges), the sheet goes
			// with it, over the ledges' tops and down their fronts.
			Vector3 moved;
			if (surface_obj != nullptr) {
				moved = Vector3(surface_obj->call("get_cliff_point", base)) - base;
			}
			pt += moved;
			if (ask && moved.length_squared() < 1e-6f) {
				// Over a convex edge (a ledge's brink) the line's chords cut the corner: keep the sheet on top of
				// the rock right under it.
				const float g = p_source->call("get_height", pt);
				pt.y = MAX(pt.y, g + 0.05f + depth);
			}
			col.points.push_back(pt);
			col.speed.push_back(v);
			col.air.push_back(air);
			col.travel.push_back(travel);
			col.dist.push_back(s_from_lip);
			prev_v = v;
			prev_p = p;
		}
		if (c == main_col) {
			face.inception = li;
			face.air_at_foot = air;
			float peak = 0.0f;
			for (int r = 0; r < col.air.size(); r++) {
				peak = MAX(peak, col.air[r]);
			}
			face.air_peak = peak;
		}
		face.columns.push_back(col);
	}
	// The sheet stops where its middle column meets standing water (a fall into a lake or the sea).
	{
		const Column &m = face.columns[main_col];
		int keep = m.points.size();
		for (int r = 1; r < m.points.size(); r++) {
			if (m.points[r].y < _water_level(m.points[r], p_source)) {
				keep = r + 1;
				break;
			}
		}
		if (keep < 2) {
			return;
		}
		if (keep < m.points.size()) {
			face.foot = m.points[keep - 1];
		}
		for (Column &col : face.columns) {
			col.points.resize(keep);
			col.speed.resize(keep);
			col.air.resize(keep);
			col.travel.resize(keep);
			col.dist.resize(keep);
		}
	}
	// Ledges: where the water strikes each one, at the speed it has there (the middle column's nearest row).
	const Array ledges = p_fall.get("ledges", Array());
	const Column &mid = face.columns[main_col];
	for (int i = 0; i < ledges.size(); i++) {
		const Dictionary l = ledges[i];
		const Vector3 at = l.get("position", Vector3());
		float best = 1e30f;
		float v = 0.0f;
		for (int r = 0; r < mid.points.size(); r++) {
			const float d = mid.points[r].distance_squared_to(at);
			if (d < best) {
				best = d;
				v = mid.speed[r];
			}
		}
		face.ledges.push_back(at);
		face.ledge_speed.push_back(v);
	}
	// The record's impact speed is a free jet's: water on the rock arrives at its own (friction-limited) speed.
	if (mid.speed.size() > 0) {
		face.impact_speed = mid.speed[mid.speed.size() - 1];
	}
	{
		const Column &a = face.columns[0];
		const Column &b = face.columns[face.columns.size() - 1];
		face.foot_width = MAX(a.points[a.points.size() - 1].distance_to(b.points[b.points.size() - 1]) - 2.0f * wet_margin, width);
	}
	face.tall_veil = spread_rate > 0.0f;
	_sky_spec(face, main_col, p_source);
	faces.push_back(face);
}

// Horizon-based specular occlusion (after Jimenez et al. 2016, "Practical Real-Time Strategies for Accurate
// Indirect Occlusion"; Lagarde and de Rousiers 2014): the film on the rock mirrors what lies out in front of the
// face, and in a gully that is mostly the opposite wall, not the sky the raster reflection probe holds. Per row of
// the middle column, the terrain's horizon is marched in five directions across the outward half-space; the open
// share of each is 1 - sin(horizon elevation) (the cosine-weighted sky above a horizon), averaged.
void PhysXWaterfalls3D::_sky_spec(Face &r_face, int p_col, Object *p_source) {
	const Column &mid = r_face.columns[p_col];
	const int rows = mid.points.size();
	r_face.sky_spec.resize(rows);
	r_face.sky_spec.fill(1.0f);
	if (p_source == nullptr || !p_source->has_method("get_height") || rows == 0) {
		return;
	}
	Vector3 out = Vector3(r_face.direction.x, 0.0f, r_face.direction.z);
	if (out.length_squared() < 1e-6f) {
		return;
	}
	out.normalize();
	const int step = 2;
	for (int r = 0; r < rows; r += step) {
		const Vector3 p = mid.points[r];
		float open = 0.0f;
		for (int a = -2; a <= 2; a++) {
			const Vector3 d = out.rotated(Vector3(0, 1, 0), a * float(Math::PI) / 6.0f);
			float hz = 0.0f;
			for (float dist = 3.0f; dist < 400.0f; dist *= 1.6f) {
				const Vector3 q = p + d * dist;
				const float g = p_source->call("get_height", q);
				hz = MAX(hz, Math::atan2(float(g - p.y), float(dist)));
			}
			open += 1.0f - Math::sin(hz);
		}
		r_face.sky_spec.set(r, open / 5.0f);
	}
	for (int r = 1; r < rows; r += step) {
		const float a = r_face.sky_spec[r - 1];
		const float b = r + 1 < rows ? r_face.sky_spec[r + 1] : a;
		r_face.sky_spec.set(r, 0.5f * (a + b));
	}
}

// Tall free falls (step 6b). The jet leaves the brink at the brink depth 0.715 y_c (Rouse 1936) and falls as a
// projectile; its surface disturbances reach the core after L_b = 6 q^0.32 m (Horeni 1956; Castillo et al. 2015),
// where the sheet comes apart into clumps and drops. The sheet is drawn to there and frays out over another L_b;
// the clumps are GPU particles launched over the break-up zone, slowed by quadratic air drag towards their
// terminal speeds (Gunn and Kinzer 1949: about 9 m/s for drops, more for clumps), spread by the jet's turbulence
// (a few per cent of its speed, Ervine and Falvey 1987) and the air's eddies, and carried by the wind.
namespace {
constexpr float CLUMP_VT_MIN = 9.0f; // m/s: rain-sized drops
constexpr float CLUMP_VT_MAX = 26.0f; // m/s: decimetre clumps
constexpr float CLUMP_SIZE_MIN = 0.35f; // m across, drawn (a clump with its own spray round it)
constexpr float CLUMP_SIZE_MAX = 1.4f;
constexpr float CLUMP_KICK = 0.05f; // of the jet's speed, random, at the break-up
constexpr float STREAK_TIME = 0.1f; // s of travel a streak covers

struct ClumpRng {
	uint32_t s;
	float next() {
		s = s * 1664525u + 1013904223u;
		uint32_t x = s;
		x ^= x >> 16;
		x *= 0x7feb352du;
		x ^= x >> 15;
		return float(x & 0xffffff) / float(0xffffff);
	}
};

const char *COLUMN_SHADER_SRC = R"(
shader_type particles;
render_mode disable_force;

// World space: the break-up zone's two ends and the jet's velocity there, the lip's across direction.
uniform vec3 zone_a;
uniform vec3 zone_b;
uniform vec3 vel_a;
uniform vec3 vel_b;
uniform vec3 across = vec3(1.0, 0.0, 0.0);
uniform float half_width = 2.0;
uniform float vt_min = 9.0;
uniform float vt_max = 26.0;
uniform float size_min = 0.35;
uniform float size_max = 1.4;
uniform float kick = 0.05;
uniform float turbulence = 0.5;
uniform vec3 wind;
uniform float floor_y = -1e9;
uniform float streak_time = 0.1;
// The cliff the water left, facing downstream: how far out from the brink its rock stands at 16 heights from the
// floor (face_out[0]) to the brink (face_out[15]). Clumps blown back against it run down it.
uniform vec3 face_point;
uniform vec3 face_normal = vec3(0.0, 0.0, 1.0);
uniform float face_out[16];

float face_at(float y) {
	float f = clamp((y - floor_y) / max(face_point.y - floor_y, 1.0), 0.0, 1.0) * 15.0;
	int i = min(int(f), 14);
	return mix(face_out[i], face_out[i + 1], f - float(i));
}

uint c_hash(uint x) {
	x ^= x >> 16u;
	x *= 0x7feb352du;
	x ^= x >> 15u;
	x *= 0x846ca68bu;
	x ^= x >> 16u;
	return x;
}

float c_rand(inout uint s) {
	s = c_hash(s);
	return float(s & 0xffffffu) / 16777215.0;
}

// The clump's streak: y along its velocity (the streak's length), x and z its size.
void orient(inout mat4 xf, vec3 v, float size) {
	float vl = max(length(v), 0.05);
	vec3 y = v / vl;
	vec3 ref = abs(y.y) < 0.99 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
	vec3 x = normalize(cross(ref, y));
	float len = max(2.5 * size, vl * streak_time);
	xf[0] = vec4(x * size, 0.0);
	xf[1] = vec4(y * len, 0.0);
	xf[2] = vec4(normalize(cross(x, y)) * size, 0.0);
}

void start() {
	uint s = c_hash(NUMBER * 747796405u + INDEX * 2891336453u + RANDOM_SEED);
	float a = c_rand(s) * 2.0 - 1.0;
	float z = c_rand(s);
	// A bigger clump falls faster.
	float k = c_rand(s);
	vec3 v = mix(vel_a, vel_b, z);
	vec3 jd = normalize(v);
	vec3 thick = normalize(cross(across, jd));
	TRANSFORM = mat4(1.0);
	TRANSFORM[3].xyz = mix(zone_a, zone_b, z) + across * a * half_width + thick * (c_rand(s) - 0.5) * 0.6;
	float ang = c_rand(s) * 6.2831853;
	VELOCITY = v + vec3(cos(ang), c_rand(s) - 0.5, sin(ang)) * kick * length(v);
	CUSTOM = vec4(mix(vt_min, vt_max, k), mix(size_min, size_max, k), c_rand(s) * 6.2831853, 0.0);
	COLOR = vec4(c_rand(s), c_rand(s), 0.0, 0.0);
	orient(TRANSFORM, VELOCITY, CUSTOM.y);
}

void process() {
	CUSTOM.w += DELTA;
	// Drag on the speed through the air (the wind and the eddy this clump is in), quadratic, so the clump tends to
	// its terminal speed vt: a = g - g |u| u / vt^2.
	vec3 eddy = vec3(cos(CUSTOM.z), 0.0, sin(CUSTOM.z)) * turbulence * COLOR.g;
	vec3 rel = VELOCITY - wind - eddy;
	VELOCITY += (vec3(0.0, -9.81, 0.0) - 9.81 * length(rel) / (CUSTOM.x * CUSTOM.x) * rel) * DELTA;
	float out_of_face = dot(TRANSFORM[3].xyz - face_point, face_normal) - face_at(TRANSFORM[3].y);
	if (out_of_face < 0.3) {
		TRANSFORM[3].xyz += face_normal * (0.3 - out_of_face);
		VELOCITY -= face_normal * min(dot(VELOCITY, face_normal), 0.0);
	}
	orient(TRANSFORM, VELOCITY, CUSTOM.y);
	COLOR.a = smoothstep(0.0, 0.4, CUSTOM.w);
	if (TRANSFORM[3].y < floor_y) {
		ACTIVE = false;
	}
}
)";

// A falling clump: a dense, rounded head with a tail of spray, turned round its own axis to face the camera.
// COLOR: r a seed, a the fade-in; the particle's transform carries the streak's direction, length and size.
const char *STREAK_SHADER_SRC = R"(
shader_type spatial;
#if defined(RT)
// Traced: stochastic transparency (Enderton et al. 2010). Each texel is either water or nothing, with the streak's
// opacity as the chance, so a ray can pass through any number of streaks without spending the traced
// transparency layers on their faint edges; the samples of a pixel average to the same coverage.
render_mode cull_disabled, diffuse_lambert_wrap, specular_disabled;
#else
render_mode blend_mix, depth_draw_never, cull_disabled, diffuse_lambert_wrap, specular_disabled;
#endif

uniform vec3 water_color : source_color = vec3(0.92, 0.94, 0.96);
uniform float opacity : hint_range(0.0, 1.0) = 0.6;
varying float v_coverage;

float s_hash(vec2 p) {
	vec3 p3 = fract(vec3(p.xyx) * 0.1031);
	p3 += dot(p3, p3.yzx + 33.33);
	return fract((p3.x + p3.y) * p3.z);
}

float s_noise(vec2 p) {
	vec2 i = floor(p);
	vec2 f = fract(p);
	vec2 u = f * f * (3.0 - 2.0 * f);
	return mix(mix(s_hash(i), s_hash(i + vec2(1.0, 0.0)), u.x), mix(s_hash(i + vec2(0.0, 1.0)), s_hash(i + vec2(1.0, 1.0)), u.x), u.y);
}

void vertex() {
	vec3 axis = MODEL_MATRIX[1].xyz;
	float w = length(MODEL_MATRIX[0].xyz);
	vec3 centre = MODEL_MATRIX[3].xyz;
	vec3 to_cam = INV_VIEW_MATRIX[3].xyz - centre;
	// Never thinner than a pixel and a half: a far streak keeps its width on screen and gives up opacity
	// instead, so the column stays a veil instead of aliasing into speckle (Persson's phone-wire AA, 2012).
	// Passes without a viewport (the path tracer's capture) keep the true width: they average many samples a pixel.
	float pixel = VIEWPORT_SIZE.y >= 1.0 ? 2.0 * length(to_cam) / max(abs(PROJECTION_MATRIX[1][1]) * VIEWPORT_SIZE.y, 1e-4) : 0.0;
	float min_w = 1.5 * pixel;
	v_coverage = min_w > 0.0 ? min(w / min_w, 1.0) : 1.0;
	w = max(w, min_w);
	vec3 side = cross(axis, to_cam);
	side = dot(side, side) > 1e-10 ? normalize(side) : normalize(MODEL_MATRIX[0].xyz);
	vec3 facing = normalize(cross(side, axis));
	if (dot(facing, to_cam) < 0.0) {
		facing = -facing;
	}
	mat4 mat_world = mat4(vec4(side * w, 0.0), vec4(axis, 0.0), vec4(facing, 0.0), vec4(centre, 1.0));
	MODELVIEW_MATRIX = VIEW_MATRIX * mat_world;
	MODELVIEW_NORMAL_MATRIX = mat3(VIEW_MATRIX) * mat3(normalize(side), normalize(axis), facing);
}

void fragment() {
	float u = UV.x * 2.0 - 1.0;
	float tail = UV.y; // 0 at the head (the front, along the velocity), 1 at the end of the tail
	float seed = COLOR.r * 97.0;
	float body = smoothstep(0.0, 0.12, tail) * pow(1.0 - tail, 1.3);
	float half_here = mix(1.0, 0.5, tail);
	float prof = 1.0 - smoothstep(0.25 * half_here, half_here, abs(u));
	float fibre = s_noise(vec2(u * 3.5 + seed, tail * 2.5 + seed * 0.37));
	ALBEDO = water_color;
	BACKLIGHT = water_color * 0.5;
	ROUGHNESS = 0.7;
	float a = clamp(prof * body * mix(0.45, 1.0, fibre) * opacity * COLOR.a * v_coverage, 0.0, 1.0);
#if defined(RT)
	ALPHA = s_hash(floor(UV * vec2(24.0, 48.0)) + seed * 13.1) < a ? 1.0 : 0.0;
	ALPHA_SCISSOR_THRESHOLD = 0.5;
#else
	ALPHA = a;
#endif
}
)";
} // namespace

String PhysXWaterfalls3D::get_column_shader_code() {
	return String(COLUMN_SHADER_SRC);
}

String PhysXWaterfalls3D::get_streak_shader_code() {
	return String(STREAK_SHADER_SRC);
}

Vector3 PhysXWaterfalls3D::_wind_at(const Vector3 &p_position) const {
	if (const WorldWeather *weather = WorldContracts::weather(); weather->has_provider()) {
		return weather->wind_at(p_position);
	}
	(void)p_position;
	return Vector3();
}

void PhysXWaterfalls3D::_build_plunge(const Dictionary &p_fall, Object *p_source) {
	Plunge pl;
	pl.id = p_fall.get("id", String());
	pl.height = p_fall.get("height", 0.0f);
	pl.discharge = p_fall.get("discharge", 0.0f);
	const Vector3 top = p_fall.get("top", Vector3());
	const Vector3 bottom = p_fall.get("bottom", Vector3());
	Vector3 dir = p_fall.get("direction", bottom - top);
	dir.y = 0.0f;
	dir = dir.length_squared() > 1e-8f ? dir.normalized() : Vector3(0, 0, 1);
	pl.direction = dir;
	const Vector3 across(-dir.z, 0.0f, dir.x);
	if (pl.discharge <= 0.0f || pl.height < min_height || _water_level(top, p_source) > top.y + 0.5f) {
		return;
	}
	const bool ask = p_source != nullptr && p_source->has_method("get_height");
	// The brink: the record's top is the bed cell above the drop, which can sit back from the edge; walk downstream
	// to where the ground falls away (steeper than 45 degrees).
	Vector3 brink = top;
	if (ask) {
		const float run = MAX(Vector2(bottom.x - top.x, bottom.z - top.z).length(), 1.0f);
		float prev = p_source->call("get_height", top);
		for (float s = 0.5f; s <= run; s += 0.5f) {
			const Vector3 q = top + dir * s;
			const float g = p_source->call("get_height", q);
			if (!Math::is_finite(g) || g < prev - 0.5f) {
				break;
			}
			brink = Vector3(q.x, g, q.z);
			prev = g;
		}
	}
	// The water across the lip: where the record's shares put it, about 4 sqrt(Q) m wide (as the contact falls).
	const PackedVector3Array lip = p_fall.get("lip_points", PackedVector3Array());
	const PackedFloat32Array share = p_fall.get("lip_share", PackedFloat32Array());
	const float lw = MAX(float(p_fall.get("lip_width", p_fall.get("width", 2.0f))), 0.6f);
	float centre = 0.0f;
	float total = 0.0f;
	for (int i = 0; i < MIN(lip.size(), share.size()); i++) {
		centre += MAX(share[i], 0.0f) * (lip[i] - top).dot(across);
		total += MAX(share[i], 0.0f);
	}
	centre = total > 0.0f ? centre / total : 0.0f;
	const float width = CLAMP(4.0f * Math::sqrt(pl.discharge), 0.6f, lw);
	pl.width = width;
	const float q = pl.discharge / width;
	const float yc = Math::pow(q * q / GRAVITY, 1.0f / 3.0f);
	const float yb = 0.715f * yc;
	const float v0 = q / MAX(yb, 1e-3f);
	pl.lip_speed = v0;
	pl.breakup = 6.0f * Math::pow(q, 0.32f);
	Vector3 lip_c = brink + across * centre;
	if (ask) {
		lip_c.y = MAX(float(p_source->call("get_height", lip_c)), brink.y);
	}
	lip_c.y += 0.5f * yb;
	pl.top = lip_c;
	// The level the column lands on: the plunge pool's, standing water's, or the ground's.
	if (p_fall.has("pool_level")) {
		pl.floor = p_fall["pool_level"];
	} else {
		const float g = ask ? float(p_source->call("get_height", bottom)) : bottom.y;
		pl.floor = MAX(Math::is_finite(g) ? g : bottom.y, _water_level(bottom, p_source));
	}
	if (pl.top.y - pl.floor < min_height) {
		return;
	}
	// Where the rock meets the jet. A heightfield cannot undercut, and a tall face that leans out (a steep slope
	// rather than a cliff) stands in the jet's path: the water rides down the rock there instead of falling free,
	// as a horsetail fall does. Down the drop, the face's run out from the lip at each height against the free jet's
	// (drag only shortens it); the jet meets the face where the rock stands beyond it for a stretch, not at a
	// rounded brink it clears again.
	const float max_run = Vector2(bottom.x - top.x, bottom.z - top.z).length() + 40.0f;
	auto ground_at = [&](const Vector3 &p_at) {
		const float g = p_source->call("get_height", p_at);
		return Math::is_finite(g) ? g : -1e30f;
	};
	float meet_y = -1e30f;
	float meet_run = 0.0f;
	if (ask) {
		const int n = 96;
		const float drop = pl.top.y - pl.floor;
		LocalVector<uint8_t> inside;
		LocalVector<float> runs;
		float s = -2.0f;
		for (int k = 0; k < n; k++) {
			const float d = drop * (k + 1) / n;
			const float y = pl.top.y - d;
			// Monotone: a lower height first drops away no nearer the lip.
			while (s < max_run && ground_at(lip_c + dir * s) >= y) {
				s += 0.25f;
			}
			const float jet = v0 * Math::sqrt(2.0f * d / GRAVITY);
			inside.push_back(s < max_run && s > jet + 0.3f ? 1 : 0);
			runs.push_back(s);
		}
		for (int k = 0; k < n; k++) {
			bool held = true;
			for (int j = k; j < MIN(k + 4, n); j++) {
				held = held && inside[j];
			}
			if (held) {
				meet_y = pl.top.y - drop * (k + 1) / n;
				meet_run = runs[k];
				break;
			}
		}
	}
	if (meet_y > -1e29f) {
		const float d_meet = pl.top.y - meet_y;
		const float drop = pl.top.y - pl.floor;
		if (d_meet < MAX(2.0f * pl.breakup, 0.15f * drop) || meet_y - pl.floor < min_height) {
			// It leaves the lip only to land on the rock at once: a fall that keeps contact all the way.
			if (contact_falls) {
				Dictionary f = p_fall.duplicate();
				f["type"] = "horsetail";
				f["spread"] = 0.03f;
				_build_face(f, p_source);
			}
			return;
		}
		// It falls free to the face, then runs down it: the column lands on the rock there and a contact sheet
		// takes the water from that point to the foot.
		if (contact_falls) {
			const Vector3 m = lip_c + dir * meet_run;
			const float lw_m = MAX(float(p_fall.get("lip_width", width)), width);
			PackedVector3Array mlip;
			for (int i = 0; i < 8; i++) {
				const Vector3 q = m + across * ((float(i) / 7.0f - 0.5f) * lw_m);
				mlip.push_back(Vector3(q.x, ground_at(q), q.z));
			}
			PackedFloat32Array mshare;
			mshare.resize(8);
			mshare.fill(1.0f / 8.0f);
			const float reach = Vector2(bottom.x - m.x, bottom.z - m.z).length() + 8.0f;
			const float mtop = ground_at(m);
			Array profiles;
			for (int line = 0; line < 3; line++) {
				PackedVector3Array prof;
				prof.push_back(Vector3(0.0f, 0.0f, 0.0f));
				prof.push_back(Vector3(reach, pl.floor - mtop, 0.0f));
				profiles.push_back(prof);
			}
			Array ledges;
			const Array all_ledges = p_fall.get("ledges", Array());
			for (int i = 0; i < all_ledges.size(); i++) {
				const Dictionary l = all_ledges[i];
				if (Vector3(l.get("position", Vector3())).y < mtop) {
					ledges.push_back(l);
				}
			}
			Dictionary f;
			f["id"] = String(pl.id) + "_face";
			f["type"] = "horsetail";
			f["top"] = Vector3(m.x, mtop, m.z);
			f["bottom"] = bottom;
			f["height"] = mtop - pl.floor;
			f["discharge"] = pl.discharge;
			f["direction"] = dir;
			f["lip_points"] = mlip;
			f["lip_share"] = mshare;
			f["lip_width"] = lw_m;
			f["face_profiles"] = profiles;
			f["ledges"] = ledges;
			f["spread"] = 0.03f;
			_build_face(f, p_source);
		}
		pl.floor = meet_y;
	}
	// The sheet: projectile columns across the water, to where it has frayed out (2 L_b) or meets the ground.
	const float lb = pl.breakup;
	const float sheet_len = 2.0f * lb;
	const int cols = CLAMP((int)Math::ceil(width / 0.35f) + 1, 4, 48);
	const Vector3 up(0, 1, 0);
	auto jet_at = [&](float t) {
		return dir * (v0 * t) - up * (0.5f * GRAVITY * t * t);
	};
	auto jet_vel = [&](float t) {
		return dir * v0 - up * (GRAVITY * t);
	};
	// Times along the jet, rows about 0.4 m apart.
	LocalVector<float> times;
	LocalVector<float> arcs;
	{
		float t = 0.0f;
		float s = 0.0f;
		times.push_back(0.0f);
		arcs.push_back(0.0f);
		while (s < sheet_len && times.size() < 512) {
			const float dt = 0.4f / MAX(jet_vel(t).length(), 0.1f);
			const Vector3 a = jet_at(t);
			t += dt;
			s += jet_at(t).distance_to(a);
			times.push_back(t);
			arcs.push_back(s);
			if (lip_c.y + jet_at(t).y < pl.floor) {
				break;
			}
		}
	}
	Face face;
	face.id = pl.id;
	face.type = "plunge";
	face.top = lip_c;
	face.direction = dir;
	face.height = pl.height;
	face.discharge = pl.discharge;
	face.width = width;
	face.plunge = plunges.size();
	for (int c = 0; c < cols; c++) {
		const float u = float(c) / (cols - 1); // 0..1 across
		const float o = (u - 0.5f) * width;
		Column col;
		col.q = MAX(1.5f * q * (1.0f - (2.0f * u - 1.0f) * (2.0f * u - 1.0f)), 0.15f * q);
		for (uint32_t r = 0; r < times.size(); r++) {
			const float t = times[r];
			const float s = arcs[r];
			// The jet widens at a few per cent of its travel (its turbulence intensity).
			const float spread = 1.0f + 0.03f * s / MAX(0.5f * width, 0.5f);
			Vector3 p = lip_c + across * (o * spread) + jet_at(t);
			if (ask && r > 0) {
				// Never inside the rock (the jet hugs a face that leans out).
				const float g = p_source->call("get_height", p);
				if (Math::is_finite(g) && p.y < g + 0.05f && s < lb) {
					p.y = g + 0.05f;
				}
			}
			col.points.push_back(p);
			col.speed.push_back(jet_vel(t).length());
			// The nappe whitens from its surface in as it goes (air drawn in by the disturbances that break it).
			col.air.push_back(0.9f * (1.0f - Math::exp(-2.5f * s / MAX(lb, 0.1f))));
			col.travel.push_back(t);
			col.dist.push_back(s);
			col.cover.push_back(CLAMP(2.0f - s / MAX(lb, 0.1f), 0.0f, 1.0f));
		}
		col.edge = MIN(o + 0.5f * width, 0.5f * width - o);
		face.columns.push_back(col);
	}
	// The break-up zone, where the clumps are launched: from 0.75 L_b, inside the fraying sheet, to 1.8 L_b.
	auto time_at_arc = [&](float p_s) {
		for (uint32_t r = 1; r < arcs.size(); r++) {
			if (arcs[r] >= p_s) {
				const float f = (p_s - arcs[r - 1]) / MAX(arcs[r] - arcs[r - 1], 1e-4f);
				return Math::lerp(times[r - 1], times[r], f);
			}
		}
		return times[times.size() - 1];
	};
	const float ta = time_at_arc(0.75f * lb);
	const float tb = time_at_arc(1.8f * lb);
	pl.zone_start = lip_c + jet_at(ta);
	pl.zone_end = lip_c + jet_at(tb);
	pl.zone_start_velocity = jet_vel(ta);
	pl.zone_end_velocity = jet_vel(tb);
	// The cliff under the brink: at 16 heights, how far out from the brink the ground first drops below that
	// height (a heightfield cliff leans out over its last cell), plus half a metre of clearance.
	pl.face_out.resize(16);
	for (int k = 0; k < 16; k++) {
		const float y = pl.floor + (lip_c.y - pl.floor) * k / 15.0f;
		float out = 0.0f;
		if (ask) {
			for (float s = -20.0f; s <= max_run; s += 0.25f) {
				const float g = p_source->call("get_height", lip_c + dir * s);
				if (Math::is_finite(g) && g < y) {
					out = s;
					break;
				}
			}
		}
		pl.face_out.set(k, MAX(out, -20.0f) + 0.5f);
	}
	_simulate_column(pl, _wind_at(lip_c.lerp(Vector3(lip_c.x, pl.floor, lip_c.z), 0.5f)) * wind_exposure, p_source);
	face.foot = pl.foot;
	face.impact_speed = pl.landing_speed;
	faces.push_back(face);
	plunges.push_back(pl);
}

// The column on the CPU: an ensemble of clumps drawn as the GPU draws them, for where the column lands, how fast,
// how wide and how far the wind carries it, and how long the slowest take.
void PhysXWaterfalls3D::_simulate_column(Plunge &r_plunge, const Vector3 &p_wind, Object *p_source) const {
	const int n = 192;
	const float dt = 1.0f / 30.0f;
	const Vector3 across(-r_plunge.direction.z, 0.0f, r_plunge.direction.x);
	auto face_at = [&](float p_y) {
		const float f = CLAMP((p_y - r_plunge.floor) / MAX(r_plunge.top.y - r_plunge.floor, 1.0f), 0.0f, 1.0f) * 15.0f;
		const int i = MIN((int)f, 14);
		return Math::lerp(r_plunge.face_out[i], r_plunge.face_out[i + 1], f - i);
	};
	auto run = [&](const Vector3 &p_air, Vector3 &r_mean, float &r_speed, float &r_time, float &r_spread) {
		ClumpRng rng{ 12345u };
		r_mean = Vector3();
		r_speed = 0.0f;
		r_time = 0.0f;
		float s1 = 0.0f;
		float s2 = 0.0f;
		for (int i = 0; i < n; i++) {
			const float a = rng.next() * 2.0f - 1.0f;
			const float z = rng.next();
			const float k = rng.next();
			const Vector3 v0 = r_plunge.zone_start_velocity.lerp(r_plunge.zone_end_velocity, z);
			Vector3 p = r_plunge.zone_start.lerp(r_plunge.zone_end, z) + across * a * 0.5f * r_plunge.width;
			const float ang = rng.next() * Math::TAU;
			Vector3 v = v0 + Vector3(Math::cos(ang), rng.next() - 0.5f, Math::sin(ang)) * CLUMP_KICK * v0.length();
			const float vt = Math::lerp(CLUMP_VT_MIN, CLUMP_VT_MAX, k);
			const float eang = rng.next() * Math::TAU;
			const Vector3 eddy = Vector3(Math::cos(eang), 0.0f, Math::sin(eang)) * column_turbulence * rng.next();
			float t = 0.0f;
			while (p.y > r_plunge.floor && t < 300.0f) {
				const Vector3 rel = v - p_air - eddy;
				v += (Vector3(0.0f, -GRAVITY, 0.0f) - rel * (GRAVITY * rel.length() / (vt * vt))) * dt;
				const float out_of_face = (p - r_plunge.top).dot(r_plunge.direction) - face_at(p.y);
				if (out_of_face < 0.3f) {
					p += r_plunge.direction * (0.3f - out_of_face);
					v -= r_plunge.direction * MIN(v.dot(r_plunge.direction), 0.0f);
				}
				p += v * dt;
				t += dt;
			}
			r_mean += p;
			r_speed += v.length();
			r_time = MAX(r_time, t);
			const float x = (p - r_plunge.top).dot(across);
			s1 += x;
			s2 += x * x;
		}
		r_mean /= n;
		r_speed /= n;
		r_spread = Math::sqrt(MAX(s2 / n - (s1 / n) * (s1 / n), 0.0f));
	};
	Vector3 mean;
	Vector3 calm;
	float speed = 0.0f;
	float time = 0.0f;
	float spread = 0.0f;
	float calm_speed = 0.0f;
	float calm_time = 0.0f;
	float calm_spread = 0.0f;
	run(p_wind, mean, speed, time, spread);
	run(Vector3(), calm, calm_speed, calm_time, calm_spread);
	(void)p_source;
	r_plunge.foot = Vector3(mean.x, r_plunge.floor, mean.z);
	r_plunge.landing_speed = speed;
	r_plunge.fall_time = time;
	r_plunge.column_width = MAX(4.0f * spread, r_plunge.width);
	r_plunge.drift = Vector2(mean.x - calm.x, mean.z - calm.z).length();
}

GPUParticles3D *PhysXWaterfalls3D::_make_column(Plunge &r_plunge, const Transform3D &p_inv) const {
	const float fallen = MAX(r_plunge.zone_start.y - r_plunge.floor, 1.0f);
	const float lifetime = r_plunge.fall_time * 1.05f + 0.5f;
	// About four clumps on each square metre of the column's face (each streak a metre or two long, partly
	// see-through, so the core reads white and the edges thin), fewer for a small flow; the particle slots stay
	// taken for the slowest clump's whole fall.
	const float w_mean = 0.5f * (r_plunge.width + r_plunge.column_width);
	const float alive = column_density * 4.0f * w_mean * fallen * CLAMP(r_plunge.discharge / 2.0f, 0.35f, 1.5f);
	const float mean_fall = MAX(fallen / MAX(0.5f * (r_plunge.landing_speed + r_plunge.zone_start_velocity.length()), 1.0f), 0.5f);
	r_plunge.streaks = CLAMP((int)(alive * lifetime / mean_fall), 256, 40000);
	GPUParticles3D *col = memnew(GPUParticles3D);
	col->set_name("FallColumn");
	col->set_transform(Transform3D(Basis(), p_inv.xform(r_plunge.zone_start)));
	col->set_amount(r_plunge.streaks);
	col->set_lifetime(lifetime);
	col->set_pre_process_time(lifetime);
	col->set_use_local_coordinates(false);
	col->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	const float reach = 0.5f * r_plunge.column_width + r_plunge.drift + Vector2(r_plunge.foot.x - r_plunge.zone_start.x, r_plunge.foot.z - r_plunge.zone_start.z).length() + 15.0f;
	col->set_visibility_aabb(AABB(Vector3(-reach, -fallen - 5.0f, -reach), Vector3(2.0f * reach, fallen + 15.0f, 2.0f * reach)));
	Ref<Shader> ps;
	ps.instantiate();
	ps->set_code(get_column_shader_code());
	Ref<ShaderMaterial> pm;
	pm.instantiate();
	pm->set_shader(ps);
	const Vector3 across(-r_plunge.direction.z, 0.0f, r_plunge.direction.x);
	pm->set_shader_parameter("zone_a", r_plunge.zone_start);
	pm->set_shader_parameter("zone_b", r_plunge.zone_end);
	pm->set_shader_parameter("vel_a", r_plunge.zone_start_velocity);
	pm->set_shader_parameter("vel_b", r_plunge.zone_end_velocity);
	pm->set_shader_parameter("across", across);
	pm->set_shader_parameter("half_width", 0.5f * r_plunge.width);
	pm->set_shader_parameter("vt_min", CLUMP_VT_MIN);
	pm->set_shader_parameter("vt_max", CLUMP_VT_MAX);
	pm->set_shader_parameter("size_min", CLUMP_SIZE_MIN);
	pm->set_shader_parameter("size_max", CLUMP_SIZE_MAX);
	pm->set_shader_parameter("kick", CLUMP_KICK);
	pm->set_shader_parameter("turbulence", column_turbulence);
	pm->set_shader_parameter("wind", _wind_at(r_plunge.top.lerp(r_plunge.foot, 0.5f)) * wind_exposure);
	pm->set_shader_parameter("face_point", r_plunge.top);
	pm->set_shader_parameter("face_normal", r_plunge.direction);
	pm->set_shader_parameter("face_out", r_plunge.face_out);
	pm->set_shader_parameter("floor_y", r_plunge.floor);
	pm->set_shader_parameter("streak_time", STREAK_TIME);
	col->set_process_material(pm);
	r_plunge.column_material = pm;
	Ref<QuadMesh> quad;
	quad.instantiate();
	Ref<Shader> ss;
	ss.instantiate();
	ss->set_code(get_streak_shader_code());
	Ref<ShaderMaterial> sm;
	sm.instantiate();
	sm->set_shader(ss);
	sm->set_render_priority(1);
	quad->set_material(sm);
	col->set_draw_pass_mesh(0, quad);
	return col;
}

String PhysXWaterfalls3D::get_contact_shader_code() {
	return String(CONTACT_SHADER_SRC);
}

void PhysXWaterfalls3D::_build_mesh() {
	if (mesh_instance == nullptr) {
		mesh_instance = memnew(MeshInstance3D);
		mesh_instance->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
		add_child(mesh_instance, false, INTERNAL_MODE_BACK);
	}
	if (material.is_null()) {
		Ref<Shader> shader;
		shader.instantiate();
		shader->set_code(get_contact_shader_code());
		material.instantiate();
		material->set_shader(shader);
		material->set_shader_parameter("wet_margin", wet_margin);
	}
	mesh_instance->set_material_override(material);
	const Transform3D inv = (is_inside_tree() ? get_global_transform() : get_transform()).affine_inverse();
	PackedVector3Array verts;
	PackedVector3Array normals;
	PackedVector2Array uvs;
	PackedVector2Array uv2s;
	PackedColorArray colors;
	PackedFloat32Array sky; // CUSTOM0.r: the reflected sky left open (horizon specular occlusion)
	PackedInt32Array indices;
	for (const Face &face : faces) {
		const int cols = face.columns.size();
		if (cols < 2) {
			continue;
		}
		const int rows = face.columns[0].points.size();
		const int base = verts.size();
		// How far the sheet has fanned out at each row (1 where it keeps its lip's width): the margin's metres and
		// the across texture coordinate scale with it, so the feathered edge and the streaks keep their size.
		const Vector3 face_across(-face.direction.z, 0.0f, face.direction.x);
		LocalVector<float> fan;
		fan.resize(rows);
		{
			const float w0 = (face.columns[cols - 1].points[0] - face.columns[0].points[0]).dot(face_across);
			for (int r = 0; r < rows; r++) {
				const float w = (face.columns[cols - 1].points[r] - face.columns[0].points[r]).dot(face_across);
				fan[r] = Math::abs(w0) > 1e-4f ? MAX(w / w0, 1.0f) : 1.0f;
			}
		}
		float across_m = 0.0f;
		for (int c = 0; c < cols; c++) {
			const Column &col = face.columns[c];
			if (c > 0) {
				across_m += col.points[0].distance_to(face.columns[c - 1].points[0]);
			}
			for (int r = 0; r < rows; r++) {
				// Metres inside the water's margin, -1..1 m packed into 0..1 (the shader feathers it).
				const float edge = CLAMP(0.5f + 0.5f * col.edge * fan[r], 0.0f, 1.0f);
				verts.push_back(inv.xform(col.points[r]));
				const Vector3 a = col.points[MIN(r + 1, rows - 1)] - col.points[MAX(r - 1, 0)];
				const Vector3 across = face.columns[MIN(c + 1, cols - 1)].points[r] - face.columns[MAX(c - 1, 0)].points[r];
				Vector3 n = a.cross(across);
				// Out of the rock: away from the face, towards the open air in front of it.
				if (n.dot(face.direction) + n.y * 0.25f < 0.0f) {
					n = -n;
				}
				normals.push_back(inv.basis.xform(n.normalized()).normalized());
				uvs.push_back(Vector2(col.travel[r], across_m * fan[r]));
				uv2s.push_back(Vector2(col.speed[r], col.dist[r]));
				// Aeration as a share of the most a sheet can hold (0.9): the streaks still show through white water.
				// A jet's unbroken share in 0..0.5; on rock, 0.75..1 carries the share of the face the flow covers.
				float cover_a;
				if (col.cover.size() > r) {
					cover_a = 0.5f * col.cover[r];
				} else {
					const Vector3 d = col.points[MIN(r + 1, rows - 1)] - col.points[MAX(r - 1, 0)];
					const float tan_slope = Math::abs(d.y) / MAX(Vector2(d.x, d.z).length(), 0.05f);
					cover_a = 0.75f + 0.25f * flow_cover(col.q, rock_step, tan_slope);
				}
				colors.push_back(Color(edge, CLAMP(col.air[r] / 0.9f, 0.0f, 1.0f), CLAMP(0.125f * face.width, 0.0f, 1.0f), cover_a));
				sky.push_back(face.sky_spec.size() > r ? face.sky_spec[r] : 1.0f);
			}
		}
		for (int c = 0; c + 1 < cols; c++) {
			for (int r = 0; r + 1 < rows; r++) {
				const int k00 = base + c * rows + r;
				const int k01 = k00 + rows; // next column
				const int k10 = k00 + 1; // next row
				const int k11 = k01 + 1;
				// Front faces wind clockwise as seen from outside: the geometric normal (right-handed) points into
				// the rock.
				const Vector3 g = (verts[k10] - verts[k00]).cross(verts[k01] - verts[k00]);
				const bool flip = g.dot(normals[k00 - 0]) > 0.0f;
				if (!flip) {
					indices.push_back(k00);
					indices.push_back(k10);
					indices.push_back(k01);
					indices.push_back(k01);
					indices.push_back(k10);
					indices.push_back(k11);
				} else {
					indices.push_back(k00);
					indices.push_back(k01);
					indices.push_back(k10);
					indices.push_back(k01);
					indices.push_back(k11);
					indices.push_back(k10);
				}
			}
		}
	}
	if (indices.is_empty()) {
		mesh_instance->set_mesh(Ref<Mesh>());
		return;
	}
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = verts;
	arrays[Mesh::ARRAY_NORMAL] = normals;
	arrays[Mesh::ARRAY_TEX_UV] = uvs;
	arrays[Mesh::ARRAY_TEX_UV2] = uv2s;
	arrays[Mesh::ARRAY_COLOR] = colors;
	arrays[Mesh::ARRAY_CUSTOM0] = sky;
	arrays[Mesh::ARRAY_INDEX] = indices;
	Ref<ArrayMesh> mesh;
	mesh.instantiate();
	mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays, Array(), Dictionary(), Mesh::ARRAY_CUSTOM_R_FLOAT << Mesh::ARRAY_FORMAT_CUSTOM0_SHIFT);
	mesh_instance->set_mesh(mesh);
}

void PhysXWaterfalls3D::_clear_effects() {
	for (Node3D *n : effects) {
		if (n != nullptr) {
			remove_child(n);
			memdelete(n);
		}
	}
	effects.clear();
	for (Plunge &pl : plunges) {
		pl.column = nullptr;
	}
}

void PhysXWaterfalls3D::_build_effects() {
	_clear_effects();
	if (Engine::get_singleton()->is_editor_hint() || (!spray && !mist)) {
		return;
	}
	const Transform3D inv = (is_inside_tree() ? get_global_transform() : get_transform()).affine_inverse();
	// The veil of a tall drop: mist from the impact, blown out along the pool by the air the falling water drags
	// down, and shed by the clumps all the way down (a share fed evenly up the column). The atomised share grows
	// with the square of the landing speed, as the contact falls', and with the length of the fall the drops are
	// stripped over.
	auto make_veil = [&](const Basis &p_basis, const Vector3 &p_foot, float p_height, float p_discharge, float p_speed, float p_width) {
		const float reach = CLAMP(6.0f + 0.3f * p_height, 8.0f, 60.0f);
		const float side = p_width + 2.0f * reach;
		const float tall = CLAMP(0.5f * p_height + 20.0f, 20.0f, 200.0f);
		PhysXWaterMist3D *m = memnew(PhysXWaterMist3D);
		m->set_name("FallVeil");
		m->set_transform(Transform3D(p_basis, inv.xform(p_foot)));
		m->set_size(Vector3(side, tall, side));
		m->set_cell_size(MAX(0.5f, MAX(side, tall) / 64.0f));
		m->set_source_position(Vector3(0.0f, 1.0f, 0.0f));
		const float half = 0.5f * p_width + 1.0f;
		m->set_source_extents(Vector3(half, 1.0f, half));
		m->set_column_height(tall - 8.0f);
		m->set_column_share(0.35f);
		m->set_jet_direction(Vector3(0.0f, 0.0f, -1.0f));
		m->set_jet_speed(MIN(0.3f * p_speed, 12.0f));
		const float vv = MAX(p_speed, 1.0f) / 10.0f;
		m->set_source_rate(mist_amount * 1e-5f * vv * vv * 1000.0f * p_discharge * 1000.0f * (1.0f + p_height / 30.0f)); // g/s
		add_child(m, false, INTERNAL_MODE_BACK);
		effects.push_back(m);
	};
	for (const Face &face : faces) {
		if (face.plunge >= 0) {
			continue; // a free jet's sheet: its column, spray and veil follow
		}
		const Vector3 across(-face.direction.z, 0.0f, face.direction.x);
		// Local frame of a fall: x across, y up, -z downstream.
		Basis b(across, Vector3(0, 1, 0), -face.direction);
		b.orthonormalize();
		const Basis lb = inv.basis * b;
		if (spray) {
			// At each ledge the sheet strikes the step: a small plunge with the kinetic power arriving there.
			for (int i = 0; i < face.ledges.size(); i++) {
				const float v = face.ledge_speed[i];
				const float power = 0.5f * 1000.0f * face.discharge * v * v; // W
				Transform3D xf(lb, inv.xform(face.ledges[i]));
				GPUParticles3D *s = make_spray(xf, v, face.width, power);
				add_child(s, false, INTERNAL_MODE_BACK);
				effects.push_back(s);
				GPUParticles3D *pf = make_spray_puffs(xf, v, face.width, power);
				add_child(pf, false, INTERNAL_MODE_BACK);
				effects.push_back(pf);
			}
			const float v = face.impact_speed;
			const float power = 0.5f * 1000.0f * face.discharge * v * v;
			GPUParticles3D *s = make_spray(Transform3D(lb, inv.xform(face.foot)), v, face.width, power);
			add_child(s, false, INTERNAL_MODE_BACK);
			effects.push_back(s);
			GPUParticles3D *pf = make_spray_puffs(Transform3D(lb, inv.xform(face.foot)), v, face.width, power);
			add_child(pf, false, INTERNAL_MODE_BACK);
			effects.push_back(pf);
		}
		// A tall drop handed over from a free jet throws the veil its column would have.
		if (mist && face.tall_veil && face.discharge >= mist_min_discharge) {
			make_veil(lb, face.foot, face.height, face.discharge, face.impact_speed, face.foot_width);
			continue;
		}
		// A trickle down the rock (spring melt, a side stream) wets it but throws no measurable mist.
		if (mist && face.discharge >= mist_min_discharge) {
			// Fine drops leave the aerated sheet all the way down: a line source along the face, densest where it
			// lands. The share of the water atomised grows with the square of the speed (as PhysXRiver3D's falls).
			const Vector3 run_v = face.foot - face.top;
			const float run = Vector2(run_v.x, run_v.z).length();
			const float reach = CLAMP(6.0f + 0.3f * face.height, 8.0f, 60.0f);
			const Vector3 size(face.width + 2.0f * reach, face.height + 0.5f * reach + 6.0f, run + 2.0f * reach);
			const Vector3 centre = (face.top + face.foot) * 0.5f + Vector3(0, 0.25f * reach, 0);
			PhysXWaterMist3D *m = memnew(PhysXWaterMist3D);
			m->set_name("FallMist");
			m->set_transform(Transform3D(lb, inv.xform(centre)));
			m->set_size(size);
			m->set_cell_size(MAX(0.5f, MAX(size.x, MAX(size.y, size.z)) / 64.0f));
			// The source: the face, from the lip to the foot (local: -z downstream, y up), a little out from it.
			const Vector3 face_mid_local = b.xform_inv((face.top + face.foot) * 0.5f - centre);
			m->set_source_position(face_mid_local + Vector3(0, 0, -0.5f));
			m->set_source_extents(Vector3(0.5f * face.width + 0.5f, 0.5f * face.height + 0.5f, 0.5f * run + 1.0f));
			m->set_jet_direction(Vector3(0.0f, 0.0f, -1.0f));
			m->set_jet_speed(MIN(0.3f * face.impact_speed, 12.0f));
			const float v = MAX(face.impact_speed, 1.0f) / 10.0f;
			m->set_source_rate(mist_amount * 1e-5f * v * v * 1000.0f * face.discharge * 1000.0f); // g/s
			add_child(m, false, INTERNAL_MODE_BACK);
			effects.push_back(m);
		}
	}
	for (Plunge &pl : plunges) {
		const Vector3 across(-pl.direction.z, 0.0f, pl.direction.x);
		Basis b(across, Vector3(0, 1, 0), -pl.direction);
		b.orthonormalize();
		const Basis lb = inv.basis * b;
		// The broken column: falling clumps from the break-up zone to the floor.
		pl.column = _make_column(pl, inv);
		add_child(pl.column, false, INTERNAL_MODE_BACK);
		effects.push_back(pl.column);
		const float v = pl.landing_speed;
		const float power = 0.5f * 1000.0f * pl.discharge * v * v; // W
		if (spray) {
			const Transform3D xf(lb, inv.xform(pl.foot));
			GPUParticles3D *s = make_spray(xf, v, pl.column_width, power);
			add_child(s, false, INTERNAL_MODE_BACK);
			effects.push_back(s);
			GPUParticles3D *pf = make_spray_puffs(xf, v, pl.column_width, power);
			add_child(pf, false, INTERNAL_MODE_BACK);
			effects.push_back(pf);
		}
		if (mist && pl.discharge >= mist_min_discharge) {
			make_veil(lb, pl.foot, pl.height, pl.discharge, v, pl.column_width);
		}
	}
}

// The standing water's level over a point (a lake's where its rectangle covers it and the ground is below the
// level, else the sea's), or a very low number with none.
float PhysXWaterfalls3D::_water_level(const Vector3 &p_position, Object *p_source) const {
	if (p_source != nullptr && p_source->has_method("get_water_level")) {
		// The source knows its own water bodies (TerrainGenerator3D: NaN on dry ground).
		const float w = p_source->call("get_water_level", p_position);
		return Math::is_finite(w) ? w : -1e30f;
	}
	float level = sea_level;
	const Vector2 xz(p_position.x, p_position.z);
	for (uint32_t i = 0; i < lake_rects.size(); i++) {
		if (lake_rects[i].has_point(xz) && lake_levels[i] > level) {
			const float ground = p_source != nullptr && p_source->has_method("get_height") ? float(p_source->call("get_height", p_position)) : p_position.y;
			if (ground < lake_levels[i]) {
				level = lake_levels[i];
			}
		}
	}
	return level;
}

void PhysXWaterfalls3D::rebuild() {
	_clear_effects();
	faces.clear();
	plunges.clear();
	Node *src = has_node(source) ? get_node(source) : nullptr;
	Node *srf = has_node(surface) ? get_node(surface) : nullptr;
	surface_obj = srf != nullptr && srf->has_method("get_cliff_point") ? srf : nullptr;
	sea_level = -1e30f;
	lake_rects.clear();
	lake_levels.clear();
	if (src != nullptr && src->has_method("get_sea_level")) {
		sea_level = src->call("get_sea_level");
	}
	if (src != nullptr && src->has_method("get_lake_results")) {
		const Array lakes = src->call("get_lake_results");
		for (int i = 0; i < lakes.size(); i++) {
			const Dictionary l = lakes[i];
			if (l.has("rect") && l.has("level")) {
				lake_rects.push_back(l["rect"]);
				lake_levels.push_back(l["level"]);
			}
		}
	}
	if ((contact_falls || plunge_falls) && src != nullptr && src->has_method("get_waterfalls")) {
		const Array falls = src->call("get_waterfalls");
		for (int i = 0; i < falls.size(); i++) {
			const Dictionary f = falls[i];
			const String type = f.get("type", String());
			if (type.is_empty() || float(f.get("height", 0.0f)) < min_height) {
				continue;
			}
			// Free falls: a jet sheet that breaks up into a falling column (step 6b); the rest cling to the rock.
			if (type == "plunge") {
				if (plunge_falls) {
					_build_plunge(f, src);
				}
			} else if (contact_falls) {
				_build_face(f, src);
			}
		}
	}
	_build_mesh();
	_build_effects();
	_exclude_from_rivers();
	_build_tubes();
}

// The water contract's view of the falls: a body in a fall is in fast, thin water (wet, pushed down), and only above
// where the fall lands, so a pool or lake below keeps answering for itself.
void PhysXWaterfalls3D::_build_tubes() {
	tubes.clear();
	for (const Face &face : faces) {
		const int nc = face.columns.size();
		if (nc == 0) {
			continue;
		}
		const float half = MAX(face.width / nc * 0.5f, 0.15f);
		for (const Column &col : face.columns) {
			if (col.edge < 0.0f) {
				continue; // wet rock beyond the water
			}
			for (int i = 0; i + 1 < col.points.size(); i++) {
				WaterTube t;
				t.a = col.points[i];
				t.b = col.points[i + 1];
				const Vector3 dir = (t.b - t.a).normalized();
				const float sa = i < col.speed.size() ? col.speed[i] : 1.0f;
				const float sb = i + 1 < col.speed.size() ? col.speed[i + 1] : sa;
				t.va = dir * sa;
				t.vb = dir * sb;
				t.ra = half;
				t.rb = half;
				t.depth = CLAMP(col.q / MAX(0.5f * (sa + sb), 0.1f), 0.01f, 0.5f); // q / v: the sheet's thickness
				tubes.push_back(t);
			}
		}
	}
	for (const Plunge &pl : plunges) {
		// The broken column from its break-up zone to the floor it lands on, widening as it falls.
		WaterTube t;
		t.a = pl.zone_start.lerp(pl.zone_end, 0.5f);
		t.b = Vector3(pl.foot.x, pl.floor, pl.foot.z);
		t.va = pl.zone_start_velocity.lerp(pl.zone_end_velocity, 0.5f);
		t.vb = Vector3(0.0f, -pl.landing_speed, 0.0f);
		t.ra = MAX(pl.width * 0.5f, 0.3f);
		t.rb = MAX(pl.column_width * 0.5f, t.ra);
		t.depth = 0.3f;
		if (t.a.y > t.b.y) {
			tubes.push_back(t);
		}
	}
	tubes_box = AABB();
	LocalVector<AABB> boxes;
	boxes.resize(tubes.size());
	float longest = 0.0f;
	for (uint32_t i = 0; i < tubes.size(); i++) {
		const WaterTube &t = tubes[i];
		AABB b(t.a, Vector3());
		b.expand_to(t.b);
		b = b.grow(MAX(t.ra, t.rb));
		boxes[i] = b;
		longest = MAX(longest, MAX(b.size.x, b.size.z));
		tubes_box = i == 0 ? b : tubes_box.merge(b);
	}
	// Cells about a tube's size (at least 4 m), at most 512 x 512 over the falls' bounds.
	tube_grid_start.clear();
	tube_grid_items.clear();
	tube_grid_w = tube_grid_h = 0;
	if (tubes.is_empty()) {
		return;
	}
	tube_grid_origin = Vector2(tubes_box.position.x, tubes_box.position.z);
	const Vector2 extent(tubes_box.size.x, tubes_box.size.z);
	tube_grid_cell = MAX(MAX(longest, 4.0f), MAX(extent.x, extent.y) / 512.0f);
	tube_grid_w = MAX(int(Math::ceil(extent.x / tube_grid_cell)), 1);
	tube_grid_h = MAX(int(Math::ceil(extent.y / tube_grid_cell)), 1);
	const int cells = tube_grid_w * tube_grid_h;
	tube_grid_start.resize(cells + 1);
	for (uint32_t &v : tube_grid_start) {
		v = 0;
	}
	auto cell_range = [&](const AABB &p_box, int &r_x0, int &r_z0, int &r_x1, int &r_z1) {
		r_x0 = CLAMP(int(Math::floor((p_box.position.x - tube_grid_origin.x) / tube_grid_cell)), 0, tube_grid_w - 1);
		r_z0 = CLAMP(int(Math::floor((p_box.position.z - tube_grid_origin.y) / tube_grid_cell)), 0, tube_grid_h - 1);
		r_x1 = CLAMP(int(Math::floor((p_box.position.x + p_box.size.x - tube_grid_origin.x) / tube_grid_cell)), 0, tube_grid_w - 1);
		r_z1 = CLAMP(int(Math::floor((p_box.position.z + p_box.size.z - tube_grid_origin.y) / tube_grid_cell)), 0, tube_grid_h - 1);
	};
	for (uint32_t i = 0; i < tubes.size(); i++) {
		int x0, z0, x1, z1;
		cell_range(boxes[i], x0, z0, x1, z1);
		for (int z = z0; z <= z1; z++) {
			for (int x = x0; x <= x1; x++) {
				tube_grid_start[z * tube_grid_w + x + 1]++;
			}
		}
	}
	for (int i = 0; i < cells; i++) {
		tube_grid_start[i + 1] += tube_grid_start[i];
	}
	tube_grid_items.resize(tube_grid_start[cells]);
	LocalVector<uint32_t> fill;
	fill.resize(cells);
	for (int i = 0; i < cells; i++) {
		fill[i] = tube_grid_start[i];
	}
	for (uint32_t i = 0; i < tubes.size(); i++) {
		int x0, z0, x1, z1;
		cell_range(boxes[i], x0, z0, x1, z1);
		for (int z = z0; z <= z1; z++) {
			for (int x = x0; x <= x1; x++) {
				tube_grid_items[fill[z * tube_grid_w + x]++] = i; // ascending: the same tube wins a tie as before
			}
		}
	}
}

const PhysXWaterfalls3D::WaterTube *PhysXWaterfalls3D::_tube_at(const Vector3 &p_position, float &r_t) const {
	if (tubes.is_empty() || !tubes_box.has_point(p_position)) {
		return nullptr;
	}
	if (tube_grid_w <= 0) {
		return nullptr;
	}
	const int gx = CLAMP(int(Math::floor((p_position.x - tube_grid_origin.x) / tube_grid_cell)), 0, tube_grid_w - 1);
	const int gz = CLAMP(int(Math::floor((p_position.z - tube_grid_origin.y) / tube_grid_cell)), 0, tube_grid_h - 1);
	const int cell = gz * tube_grid_w + gx;
	const WaterTube *best = nullptr;
	float best_d = Math::INF;
	for (uint32_t k = tube_grid_start[cell]; k < tube_grid_start[cell + 1]; k++) {
		const WaterTube &t = tubes[tube_grid_items[k]];
		const Vector3 ab = t.b - t.a;
		const float len2 = ab.length_squared();
		const float s = len2 > 1e-8f ? CLAMP((p_position - t.a).dot(ab) / len2, 0.0f, 1.0f) : 0.0f;
		const float d = p_position.distance_to(t.a + ab * s);
		const float r = Math::lerp(t.ra, t.rb, s);
		if (d <= r && d < best_d) {
			best_d = d;
			best = &t;
			r_t = s;
		}
	}
	return best;
}

float PhysXWaterfalls3D::contract_water_height_at(const Vector3 &p_position) const {
	float s = 0.0f;
	const WaterTube *t = _tube_at(p_position, s);
	return t ? p_position.y + t->depth : -Math::INF;
}

Vector3 PhysXWaterfalls3D::contract_water_flow_at(const Vector3 &p_position) const {
	float s = 0.0f;
	const WaterTube *t = _tube_at(p_position, s);
	return t ? t->va.lerp(t->vb, s) : Vector3();
}

// The rivers draw their own falls from their beds: hand them the lips drawn here, so a contact fall is not also a
// free jet leaving the face.
void PhysXWaterfalls3D::_exclude_from_rivers() {
	if (!is_inside_tree()) {
		return;
	}
	PackedVector3Array lips;
	for (const Face &face : faces) {
		lips.push_back(face.top);
		lips.push_back(face.foot);
	}
	LocalVector<Node *> stack;
	stack.push_back(get_tree()->get_root());
	while (!stack.is_empty()) {
		Node *n = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		if (PhysXRiver3D *river = Object::cast_to<PhysXRiver3D>(n)) {
			if (river->get_fall_exclusions() != lips) {
				river->set_fall_exclusions(lips);
			}
		}
		for (int i = 0; i < n->get_child_count(); i++) {
			stack.push_back(n->get_child(i));
		}
	}
}

Array PhysXWaterfalls3D::get_contact_falls() const {
	Array out;
	for (const Face &face : faces) {
		if (face.plunge >= 0) {
			continue;
		}
		Dictionary d;
		d["id"] = face.id;
		d["type"] = face.type;
		d["height"] = face.height;
		d["discharge"] = face.discharge;
		d["inception_length"] = face.inception;
		d["air_at_foot"] = face.air_at_foot;
		d["air_peak"] = face.air_peak;
		d["impact_speed"] = face.impact_speed;
		d["ledges"] = face.ledges.size();
		d["rows"] = face.columns.is_empty() ? 0 : face.columns[0].points.size();
		out.push_back(d);
	}
	return out;
}

Array PhysXWaterfalls3D::get_plunge_falls() const {
	Array out;
	for (const Plunge &pl : plunges) {
		Dictionary d;
		d["id"] = pl.id;
		d["height"] = pl.height;
		d["discharge"] = pl.discharge;
		d["width"] = pl.width;
		d["top"] = pl.top;
		d["lip_speed"] = pl.lip_speed;
		d["breakup_length"] = pl.breakup;
		d["foot"] = pl.foot;
		d["landing_speed"] = pl.landing_speed;
		d["fall_time"] = pl.fall_time;
		d["column_width"] = pl.column_width;
		d["drift"] = pl.drift;
		d["streaks"] = pl.streaks;
		out.push_back(d);
	}
	return out;
}

void PhysXWaterfalls3D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			set_process_internal(true);
			WorldContracts::register_water(this);
		} break;
		case NOTIFICATION_EXIT_TREE: {
			WorldContracts::unregister_water(this);
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
			water_time += get_process_delta_time();
			if (material.is_valid() && !faces.is_empty()) {
				material->set_shader_parameter(SNAME("water_time"), (float)Math::fmod(water_time, 3600.0));
			}
			// The wind on the falling columns, twice a second.
			wind_wait -= get_process_delta_time();
			if (wind_wait <= 0.0 && !plunges.is_empty()) {
				wind_wait = 0.5;
				for (const Plunge &pl : plunges) {
					if (pl.column_material.is_valid()) {
						pl.column_material->set_shader_parameter(SNAME("wind"), _wind_at(pl.top.lerp(pl.foot, 0.5f)) * wind_exposure);
					}
				}
			}
		} break;
	}
}

void PhysXWaterfalls3D::set_source(const NodePath &p_path) {
	source = p_path;
}

void PhysXWaterfalls3D::set_surface(const NodePath &p_path) {
	surface = p_path;
}

void PhysXWaterfalls3D::set_contact_falls(bool p_enabled) {
	contact_falls = p_enabled;
}

void PhysXWaterfalls3D::set_plunge_falls(bool p_enabled) {
	plunge_falls = p_enabled;
}

void PhysXWaterfalls3D::set_column_density(float p_density) {
	column_density = MAX(p_density, 0.0f);
}

void PhysXWaterfalls3D::set_wind_exposure(float p_share) {
	wind_exposure = MAX(p_share, 0.0f);
}

void PhysXWaterfalls3D::set_column_turbulence(float p_speed) {
	column_turbulence = MAX(p_speed, 0.0f);
}

void PhysXWaterfalls3D::set_spray(bool p_enabled) {
	spray = p_enabled;
}

void PhysXWaterfalls3D::set_mist(bool p_enabled) {
	mist = p_enabled;
}

void PhysXWaterfalls3D::set_mist_amount(float p_amount) {
	mist_amount = MAX(p_amount, 0.0f);
}

void PhysXWaterfalls3D::set_mist_min_discharge(float p_q) {
	mist_min_discharge = MAX(p_q, 0.0f);
	if (is_inside_tree()) {
		_build_effects();
	}
}

void PhysXWaterfalls3D::set_min_height(float p_height) {
	min_height = MAX(p_height, 0.0f);
}

void PhysXWaterfalls3D::set_rock_roughness(float p_ks) {
	rock_roughness = MAX(p_ks, 0.001f);
}

void PhysXWaterfalls3D::set_friction_factor(float p_f) {
	friction_factor = MAX(p_f, 0.005f);
}

void PhysXWaterfalls3D::set_wet_margin(float p_margin) {
	wet_margin = MAX(p_margin, 0.0f);
	if (material.is_valid()) {
		material->set_shader_parameter("wet_margin", wet_margin);
	}
}

float PhysXWaterfalls3D::get_wet_margin() const {
	return wet_margin;
}

void PhysXWaterfalls3D::set_rock_step(float p_step) {
	rock_step = MAX(p_step, 0.01f);
}

float PhysXWaterfalls3D::get_rock_step() const {
	return rock_step;
}

// Flow down a stepped or ledged face (Chanson 2001, "The Hydraulics of Stepped Chutes and Spillways"): with
// critical depth y_c = (q^2/g)^(1/3) and step height h, step length l, the water falls from step to step as free
// nappes up to y_c/h = 0.89 - 0.4 h/l and skims over the steps as one coherent stream from y_c/h = 1.2 - 0.325 h/l.
// In nappe flow the rock between the nappes shows (wet); the cover rises through the transition regime.
float PhysXWaterfalls3D::flow_cover(float p_q, float p_step, float p_tan_slope) {
	const float hl = CLAMP(p_tan_slope, 0.1f, 2.5f);
	const float yc = Math::pow(MAX(p_q, 0.0f) * MAX(p_q, 0.0f) / 9.81f, 1.0f / 3.0f);
	const float r = yc / MAX(p_step, 0.01f);
	const float nappe = MAX(0.89f - 0.4f * hl, 0.12f);
	const float skim = MAX(1.2f - 0.325f * hl, nappe + 0.2f);
	float t = CLAMP((r - 0.5f * nappe) / (skim - 0.5f * nappe), 0.0f, 1.0f);
	t = t * t * (3.0f - 2.0f * t);
	return 0.3f + 0.7f * t;
}

void PhysXWaterfalls3D::set_row_spacing(float p_spacing) {
	row_spacing = MAX(p_spacing, 0.25f);
}

void PhysXWaterfalls3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("rebuild"), &PhysXWaterfalls3D::rebuild);
	ClassDB::bind_method(D_METHOD("get_contact_falls"), &PhysXWaterfalls3D::get_contact_falls);
	ClassDB::bind_method(D_METHOD("set_source", "path"), &PhysXWaterfalls3D::set_source);
	ClassDB::bind_method(D_METHOD("get_source"), &PhysXWaterfalls3D::get_source);
	ClassDB::bind_method(D_METHOD("set_surface", "path"), &PhysXWaterfalls3D::set_surface);
	ClassDB::bind_method(D_METHOD("get_surface"), &PhysXWaterfalls3D::get_surface);
	ClassDB::bind_method(D_METHOD("set_contact_falls", "enabled"), &PhysXWaterfalls3D::set_contact_falls);
	ClassDB::bind_method(D_METHOD("get_contact_falls_enabled"), &PhysXWaterfalls3D::get_contact_falls_enabled);
	ClassDB::bind_method(D_METHOD("get_plunge_falls"), &PhysXWaterfalls3D::get_plunge_falls);
	ClassDB::bind_method(D_METHOD("set_plunge_falls", "enabled"), &PhysXWaterfalls3D::set_plunge_falls);
	ClassDB::bind_method(D_METHOD("get_plunge_falls_enabled"), &PhysXWaterfalls3D::get_plunge_falls_enabled);
	ClassDB::bind_method(D_METHOD("set_column_density", "density"), &PhysXWaterfalls3D::set_column_density);
	ClassDB::bind_method(D_METHOD("get_column_density"), &PhysXWaterfalls3D::get_column_density);
	ClassDB::bind_method(D_METHOD("set_wind_exposure", "share"), &PhysXWaterfalls3D::set_wind_exposure);
	ClassDB::bind_method(D_METHOD("get_wind_exposure"), &PhysXWaterfalls3D::get_wind_exposure);
	ClassDB::bind_method(D_METHOD("set_column_turbulence", "speed"), &PhysXWaterfalls3D::set_column_turbulence);
	ClassDB::bind_method(D_METHOD("get_column_turbulence"), &PhysXWaterfalls3D::get_column_turbulence);
	ClassDB::bind_static_method("PhysXWaterfalls3D", D_METHOD("get_column_shader_code"), &PhysXWaterfalls3D::get_column_shader_code);
	ClassDB::bind_static_method("PhysXWaterfalls3D", D_METHOD("get_streak_shader_code"), &PhysXWaterfalls3D::get_streak_shader_code);
	ClassDB::bind_method(D_METHOD("set_spray", "enabled"), &PhysXWaterfalls3D::set_spray);
	ClassDB::bind_method(D_METHOD("get_spray"), &PhysXWaterfalls3D::get_spray);
	ClassDB::bind_method(D_METHOD("set_mist", "enabled"), &PhysXWaterfalls3D::set_mist);
	ClassDB::bind_method(D_METHOD("get_mist"), &PhysXWaterfalls3D::get_mist);
	ClassDB::bind_method(D_METHOD("set_mist_amount", "amount"), &PhysXWaterfalls3D::set_mist_amount);
	ClassDB::bind_method(D_METHOD("get_mist_amount"), &PhysXWaterfalls3D::get_mist_amount);
	ClassDB::bind_method(D_METHOD("set_mist_min_discharge", "discharge"), &PhysXWaterfalls3D::set_mist_min_discharge);
	ClassDB::bind_method(D_METHOD("get_mist_min_discharge"), &PhysXWaterfalls3D::get_mist_min_discharge);
	ClassDB::bind_method(D_METHOD("set_min_height", "height"), &PhysXWaterfalls3D::set_min_height);
	ClassDB::bind_method(D_METHOD("get_min_height"), &PhysXWaterfalls3D::get_min_height);
	ClassDB::bind_method(D_METHOD("set_rock_roughness", "ks"), &PhysXWaterfalls3D::set_rock_roughness);
	ClassDB::bind_method(D_METHOD("get_rock_roughness"), &PhysXWaterfalls3D::get_rock_roughness);
	ClassDB::bind_method(D_METHOD("set_friction_factor", "f"), &PhysXWaterfalls3D::set_friction_factor);
	ClassDB::bind_method(D_METHOD("get_friction_factor"), &PhysXWaterfalls3D::get_friction_factor);
	ClassDB::bind_method(D_METHOD("set_wet_margin", "margin"), &PhysXWaterfalls3D::set_wet_margin);
	ClassDB::bind_method(D_METHOD("get_wet_margin"), &PhysXWaterfalls3D::get_wet_margin);
	ClassDB::bind_method(D_METHOD("set_rock_step", "step"), &PhysXWaterfalls3D::set_rock_step);
	ClassDB::bind_method(D_METHOD("get_rock_step"), &PhysXWaterfalls3D::get_rock_step);
	ClassDB::bind_static_method("PhysXWaterfalls3D", D_METHOD("flow_cover", "q", "step", "tan_slope"), &PhysXWaterfalls3D::flow_cover);
	ClassDB::bind_static_method("PhysXWaterfalls3D", D_METHOD("get_contact_shader_code"), &PhysXWaterfalls3D::get_contact_shader_code);
	ClassDB::bind_method(D_METHOD("set_row_spacing", "spacing"), &PhysXWaterfalls3D::set_row_spacing);
	ClassDB::bind_method(D_METHOD("get_row_spacing"), &PhysXWaterfalls3D::get_row_spacing);
	ClassDB::bind_static_method("PhysXWaterfalls3D", D_METHOD("inception_length", "q", "sin_slope", "ks"), &PhysXWaterfalls3D::inception_length);
	ClassDB::bind_static_method("PhysXWaterfalls3D", D_METHOD("equilibrium_air", "sin_slope"), &PhysXWaterfalls3D::equilibrium_air);

	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "source"), "set_source", "get_source");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "surface"), "set_surface", "get_surface");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "contact_falls"), "set_contact_falls", "get_contact_falls_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "plunge_falls"), "set_plunge_falls", "get_plunge_falls_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "column_density", PROPERTY_HINT_RANGE, "0,4,0.01,or_greater"), "set_column_density", "get_column_density");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "column_turbulence", PROPERTY_HINT_RANGE, "0,5,0.05,suffix:m/s"), "set_column_turbulence", "get_column_turbulence");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "wind_exposure", PROPERTY_HINT_RANGE, "0,1,0.01,or_greater"), "set_wind_exposure", "get_wind_exposure");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "spray"), "set_spray", "get_spray");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "mist"), "set_mist", "get_mist");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "mist_amount", PROPERTY_HINT_RANGE, "0,10,0.01,or_greater"), "set_mist_amount", "get_mist_amount");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "mist_min_discharge", PROPERTY_HINT_RANGE, "0,10,0.01,or_greater,suffix:m\u00b3/s"), "set_mist_min_discharge", "get_mist_min_discharge");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "min_height", PROPERTY_HINT_RANGE, "0,100,0.1,or_greater,suffix:m"), "set_min_height", "get_min_height");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "rock_roughness", PROPERTY_HINT_RANGE, "0.001,1,0.001,suffix:m"), "set_rock_roughness", "get_rock_roughness");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "friction_factor", PROPERTY_HINT_RANGE, "0.005,1,0.001"), "set_friction_factor", "get_friction_factor");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "wet_margin", PROPERTY_HINT_RANGE, "0,3,0.05,suffix:m"), "set_wet_margin", "get_wet_margin");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "rock_step", PROPERTY_HINT_RANGE, "0.05,5,0.05,suffix:m"), "set_rock_step", "get_rock_step");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "row_spacing", PROPERTY_HINT_RANGE, "0.25,10,0.05,suffix:m"), "set_row_spacing", "get_row_spacing");
}

PhysXWaterfalls3D::PhysXWaterfalls3D() {}

PhysXWaterfalls3D::~PhysXWaterfalls3D() {}
