/**************************************************************************/
/*  weather_ground_mist.cpp                                               */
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

// Ground mist (docs/ideas/ground-mist.md): shallow radiation fog over open ground. It forms on clear, calm, humid
// nights in a layer a metre or two deep, deeper in the hollows the cooled air drains into, and goes within an hour or
// so of sunrise or in a wind (Price 2019: only where the air near the ground is near still; Smith et al. 2021,
// LANFEX). It is never an even sheet: the nocturnal layer's submeso motions (meanders and drainage pulses from about
// ten metres up, their time scale growing with their size; Mahrt 2009, Mahrt and Mills 2009) carry it in banks across
// a field, and a breeze frays the top into wisps. Drawn as Wronski's (2014) and Hillaire's (2015) froxel density, a
// fog shader round the camera over the ground: the layer's top per point is the depth there (the hollows' from the
// ground round them) times a lognormal bank field of two octaves, mean 1, carried by the wind near the ground and
// drifting off it, evolving at a rate set by each octave's size; tendrils stretched downwind rise off the top. Past
// the froxels its mean goes to the environment's exponential height fog (weather_haze.cpp).

#include "weather_map_3d.h"

#include "scene/3d/fog_volume.h"
#include "scene/resources/environment.h"
#include "scene/resources/image_texture.h"

float WeatherMap3D::_ground_mist_target() const {
	const Vector3 at = _follow_position();
	const float wet = CLAMP(get_wetness_at(at), 0.0f, 1.0f);
	// Air near saturation (wet ground feeds the cooled layer; Bergot and Guedalia 1994), calm (Price 2019's near still
	// air: a 10 m wind under about 1.5 m/s, gone by 4), a clear sky to cool under, no sun to burn it off.
	float humid = Math::smoothstep(0.86f, 0.97f, cur_air_humidity + 0.06f * wet);
	const float calm = 1.0f - Math::smoothstep(1.5f, 4.0f, cur_wind_speed);
	const float clear = 1.0f - 0.7f * CLAMP(cur_cloud_cover, 0.0f, 1.0f);
	const float dark = 1.0f - Math::smoothstep(0.07f, 0.31f, cur_sun_sine); // 4 to 18 degrees up
	if (cur_air_temperature < -12.0f) {
		humid *= 0.3f; // Ice fog is another thing.
	}
	return humid * calm * clear * dark;
}

// It forms over about an hour and goes in about 45 minutes, sooner in a wind.
void WeatherMap3D::_update_ground_mist(float p_dt_h) {
	if (!ground_mist || p_dt_h <= 0.0f) {
		return;
	}
	const float target = _ground_mist_target();
	const float form = 1.0f - Math::exp(-p_dt_h / 1.0f);
	const float lift = 1.0f - Math::exp(-p_dt_h * (1.0f + cur_wind_speed / 3.0f) / 0.75f);
	ground_mist_amount += (target - ground_mist_amount) * (target > ground_mist_amount ? form : lift);
	if (ground_mist_amount < 0.01f && target <= 0.0f) {
		ground_mist_amount = 0.0f;
	}
}

float WeatherMap3D::_ground_mist_effective_amount() const {
	if (!ground_mist) {
		return 0.0f;
	}
	return ground_mist_override >= 0.0f ? ground_mist_override : ground_mist_amount;
}

// The ground round the camera on a grid (WorldGround.height_at, else the terrain the weather sees, else the map's
// ground), and each texel's hollow: how far it lies under the mean of the ground about 30 m round it.
void WeatherMap3D::_bake_ground_mist(const Vector3 &p_at, float p_radius) {
	const int n = GROUND_MIST_N;
	ground_mist_step = 2.0f * p_radius / (n - 1);
	ground_mist_origin = Vector2(p_at.x, p_at.z) - Vector2(p_radius, p_radius);
	LocalVector<float> g;
	g.resize(n * n);
	const WorldGround *wg = WorldContracts::ground();
	const bool contract = wg && (wg->has_provider() || wg->get_script_instance());
	float lo = 1e30f;
	float hi = -1e30f;
	for (int z = 0; z < n; z++) {
		for (int x = 0; x < n; x++) {
			const Vector3 p(ground_mist_origin.x + x * ground_mist_step, p_at.y + 50.0f, ground_mist_origin.y + z * ground_mist_step);
			float y = contract ? wg->height_at(p) : (terrain_wind.valid ? get_terrain_ground_at(p) : ground_height);
			if (!Math::is_finite(y)) {
				y = ground_height;
			}
			g[z * n + x] = y;
			lo = MIN(lo, y);
			hi = MAX(hi, y);
		}
	}
	ground_mist_lo = lo;
	ground_mist_hi = hi;
	// Box mean by a summed-area table.
	const int k = MAX(1, int(Math::round(30.0f / ground_mist_step)));
	LocalVector<double> sat;
	sat.resize((n + 1) * (n + 1));
	for (int i = 0; i < (n + 1) * (n + 1); i++) {
		sat[i] = 0.0;
	}
	for (int z = 0; z < n; z++) {
		for (int x = 0; x < n; x++) {
			sat[(z + 1) * (n + 1) + x + 1] = g[z * n + x] + sat[z * (n + 1) + x + 1] + sat[(z + 1) * (n + 1) + x] - sat[z * (n + 1) + x];
		}
	}
	ground_mist_ground.resize(n * n * 2);
	Vector<uint8_t> bytes;
	bytes.resize(n * n * 8);
	float *b = reinterpret_cast<float *>(bytes.ptrw());
	for (int z = 0; z < n; z++) {
		for (int x = 0; x < n; x++) {
			const int x0 = MAX(x - k, 0), x1 = MIN(x + k + 1, n);
			const int z0 = MAX(z - k, 0), z1 = MIN(z + k + 1, n);
			const double sum = sat[z1 * (n + 1) + x1] - sat[z0 * (n + 1) + x1] - sat[z1 * (n + 1) + x0] + sat[z0 * (n + 1) + x0];
			const float mean = float(sum / double((x1 - x0) * (z1 - z0)));
			const int i = z * n + x;
			const float hollow = MAX(mean - g[i], 0.0f);
			ground_mist_ground[i * 2 + 0] = g[i];
			ground_mist_ground[i * 2 + 1] = hollow;
			b[i * 2 + 0] = g[i];
			b[i * 2 + 1] = hollow;
		}
	}
	Ref<Image> img = Image::create_from_data(n, n, false, Image::FORMAT_RGF, bytes);
	if (ground_mist_texture.is_valid() && ground_mist_texture->get_width() == n) {
		ground_mist_texture->update(img);
	} else {
		ground_mist_texture = ImageTexture::create_from_image(img);
	}
}

Vector2 WeatherMap3D::_ground_mist_ground_at(const Vector3 &p_position) const {
	const int n = GROUND_MIST_N;
	if (ground_mist_ground.size() != uint32_t(n * n * 2) || ground_mist_step <= 0.0f) {
		return Vector2(terrain_wind.valid ? get_terrain_ground_at(p_position) : ground_height, 0.0f);
	}
	const float fx = (p_position.x - ground_mist_origin.x) / ground_mist_step;
	const float fz = (p_position.z - ground_mist_origin.y) / ground_mist_step;
	if (fx < 0.0f || fz < 0.0f || fx > float(n - 1) || fz > float(n - 1)) {
		return Vector2(terrain_wind.valid ? get_terrain_ground_at(p_position) : ground_height, 0.0f);
	}
	const int x0 = MIN(int(fx), n - 2);
	const int z0 = MIN(int(fz), n - 2);
	const float tx = fx - x0;
	const float tz = fz - z0;
	const float *g = ground_mist_ground.ptr();
	Vector2 r;
	for (int c = 0; c < 2; c++) {
		const float a = Math::lerp(g[(z0 * n + x0) * 2 + c], g[(z0 * n + x0 + 1) * 2 + c], tx);
		const float bb = Math::lerp(g[((z0 + 1) * n + x0) * 2 + c], g[((z0 + 1) * n + x0 + 1) * 2 + c], tx);
		r[c] = Math::lerp(a, bb, tz);
	}
	return r;
}

// The mean top: the depth on the flat, half as much again per metre of hollow (to four times), the amount's square
// root (a forming mist deepens and thickens together).
float WeatherMap3D::get_ground_mist_depth_at(Vector3 p_position) const {
	const float amount = _ground_mist_effective_amount();
	if (amount <= 0.0f) {
		return 0.0f;
	}
	const float hollow = _ground_mist_ground_at(p_position).y;
	return ground_mist_depth * Math::sqrt(amount) * (1.0f + 0.5f * MIN(hollow, 6.0f));
}

float WeatherMap3D::get_ground_mist_at(Vector3 p_position) const {
	const float amount = _ground_mist_effective_amount();
	if (amount <= 0.0f) {
		return 0.0f;
	}
	const Vector2 gh = _ground_mist_ground_at(p_position);
	const float top = ground_mist_depth * Math::sqrt(amount) * (1.0f + 0.5f * MIN(gh.y, 6.0f));
	const float soft = 0.15f + 0.25f * top;
	const float above = p_position.y - gh.x;
	if (above < -1.0f) {
		return 0.0f;
	}
	// The near-field fluid's share and the valley fog's pool, as the shader.
	float e = 1.0f - Math::smoothstep(2.0f, 6.0f, get_valley_fog_depth_at(p_position));
	if (ground_mist_near.w > 0.0f) {
		e *= Math::smoothstep(0.6f * ground_mist_near.w, ground_mist_near.w, Vector2(p_position.x - ground_mist_near.x, p_position.z - ground_mist_near.z).length());
	}
	return ground_mist_density * Math::sqrt(amount) * (1.0f - Math::smoothstep(top - soft, top + soft, above)) * e;
}

static const char *GROUND_MIST_SHADER = R"(shader_type fog;
uniform sampler2D ground_map : filter_linear, repeat_disable;
uniform vec4 ground_rect; // origin x, z; span from the first texel centre to the last; texels
uniform float density;
uniform float depth;
uniform vec3 centre_radius;
uniform vec2 drift;
uniform vec2 meander;
uniform float evolve;
uniform vec2 wind_dir = vec2(1.0, 0.0);
uniform float wisps;
uniform vec3 ms_light;
uniform vec4 near_field; // a near-field mist (VegetationMist3D's fluid): centre x, z, radius; z 0: none
uniform sampler2D valley_map : filter_linear, repeat_disable; // the valley fog: its top and depth per map cell
uniform vec4 valley_rect;
uniform bool valley_on;

float mist_hash(ivec3 c) {
	uint h = (uint(c.x) * 73856093u) ^ (uint(c.y) * 19349663u) ^ (uint(c.z) * 83492791u);
	h ^= h >> 16u;
	h *= 0x7feb352du;
	h ^= h >> 15u;
	h *= 0x846ca68bu;
	h ^= h >> 16u;
	return float(h & 0xffffffu) / 16777216.0;
}
float mist_noise(vec3 p) {
	vec3 i = floor(p);
	vec3 f = p - i;
	f = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
	ivec3 c = ivec3(i);
	float x00 = mix(mist_hash(c), mist_hash(c + ivec3(1, 0, 0)), f.x);
	float x10 = mix(mist_hash(c + ivec3(0, 1, 0)), mist_hash(c + ivec3(1, 1, 0)), f.x);
	float x01 = mix(mist_hash(c + ivec3(0, 0, 1)), mist_hash(c + ivec3(1, 0, 1)), f.x);
	float x11 = mix(mist_hash(c + ivec3(0, 1, 1)), mist_hash(c + ivec3(1, 1, 1)), f.x);
	return mix(mix(x00, x10, f.y), mix(x01, x11, f.y), f.z);
}

void fog() {
	vec3 p = WORLD_POSITION;
	vec2 uv = ((p.xz - ground_rect.xy) / ground_rect.z * (ground_rect.w - 1.0) + 0.5) / ground_rect.w;
	vec2 gh = textureLod(ground_map, uv, 0.0).rg;
	float above = p.y - gh.x;
	float e = 1.0 - smoothstep(0.8 * centre_radius.z, centre_radius.z, length(p.xz - centre_radius.xy));
	// Banks: two octaves, about 60 m and 20 m, the larger carried by the wind near the ground, the smaller meandering
	// off it; each evolves over a time that grows with its size (2 min, 40 s). Lognormal, cut at 0.4 of its mean so
	// about a third of the ground lies clear between banks (patches, BCFG), scaled back to mean 1 (both constants
	// fitted over this noise: log mean 0.526, mean of the cut 0.664).
	vec2 q = p.xz - drift;
	float n = mist_noise(vec3(q / 60.0, evolve / 120.0)) * 0.65 + mist_noise(vec3((q - meander) / 20.0, evolve / 40.0 + 7.3)) * 0.35;
	float bank = max(exp(1.3 * 0.9 * (n - 0.5) * 6.0 - 0.526) - 0.4, 0.0) / 0.664;
	float top = depth * (1.0 + 0.5 * min(gh.y, 6.0)) * bank;
	float soft = 0.15 + 0.25 * top;
	float body = (1.0 - smoothstep(top - soft, top + soft, above)) * smoothstep(0.0, 0.3, top);
	// Wisps: tendrils about 6 m along the wind and 1.5 m across, rising off the top and thinning as they go.
	float wisp = 0.0;
	if (wisps > 0.0) {
		vec3 c = vec3(dot(q, wind_dir) / 6.0, (above - top) / max(top, 0.5) - evolve * 0.03, dot(q, vec2(-wind_dir.y, wind_dir.x)) / 1.5);
		float w = mist_noise(c) * 0.6 + mist_noise(c * 2.1 + vec3(0.31, 0.57, 0.19)) * 0.4;
		float band = smoothstep(top - soft, top, above) * (1.0 - smoothstep(top, 2.5 * top + 1.0, above));
		wisp = wisps * 0.7 * smoothstep(0.52, 0.8, w) * band;
	}
	// Inside a near-field mist the fluid carries it (its outer 40% thins as this comes in); inside the valley fog's
	// deep pool the shallow layer is part of that fog.
	if (near_field.z > 0.0) {
		e *= smoothstep(0.6 * near_field.z, near_field.z, length(p.xz - near_field.xy));
	}
	if (valley_on) {
		vec2 vuv = (p.xz - valley_rect.xy) / valley_rect.zw;
		e *= 1.0 - smoothstep(2.0, 6.0, texture(valley_map, vuv).g);
	}
	DENSITY = density * (body + wisp) * e * step(-1.0, above);
	ALBEDO = vec3(1.0);
	// The light scattered many times inside (optical depths of a few), as the valley fog adds it. The froxel pass
	// multiplies EMISSION by DENSITY itself.
	EMISSION = ms_light;
}
)";

void WeatherMap3D::_apply_ground_mist(bool p_active, const Vector3 &p_at, float p_reach, float p_dt) {
	if (!p_active) {
		if (ground_mist_volume) {
			ground_mist_volume->queue_free();
			ground_mist_volume = nullptr;
		}
		return;
	}
	const float radius = MAX(p_reach, 100.0f);
	{
		const float baked = ground_mist_step * 0.5f * (GROUND_MIST_N - 1);
		const Vector2 baked_centre = ground_mist_origin + Vector2(baked, baked);
		if (ground_mist_texture.is_null() || Math::abs(baked - radius) > 0.1f * radius || Vector2(p_at.x, p_at.z).distance_to(baked_centre) > 0.125f * radius) {
			_bake_ground_mist(p_at, radius);
		}
	}
	const Vector2 baked_centre = ground_mist_origin + Vector2(0.5f, 0.5f) * ground_mist_step * (GROUND_MIST_N - 1);
	if (!ground_mist_volume) {
		if (ground_mist_material.is_null()) {
			Ref<Shader> sh;
			sh.instantiate();
			sh->set_code(GROUND_MIST_SHADER);
			ground_mist_material.instantiate();
			ground_mist_material->set_shader(sh);
		}
		ground_mist_volume = memnew(FogVolume);
		ground_mist_volume->set_shape(RSE::FOG_VOLUME_SHAPE_BOX);
		ground_mist_volume->set_material(ground_mist_material);
		ground_mist_volume->set_as_top_level(true);
		add_child(ground_mist_volume, false, INTERNAL_MODE_BACK);
	}
	// The air a couple of metres up carries the banks; the meander turns slowly about it (a 10 minute swing) at
	// 0.4 m/s, the submeso motions' own drift.
	const float dt = MAX(p_dt, 0.0f);
	const Vector3 w = get_wind_at(p_at, 2.0f);
	const Vector2 w2(w.x, w.z);
	ground_mist_time += dt;
	ground_mist_drift += w2 * dt;
	const float swing = ground_mist_time * Math::TAU / 600.0f;
	ground_mist_meander += Vector2(Math::cos(swing), Math::sin(swing)) * 0.4f * dt;
	const float amount = _ground_mist_effective_amount();
	const float span = ground_mist_step * (GROUND_MIST_N - 1);
	ShaderMaterial *m = ground_mist_material.ptr();
	m->set_shader_parameter("ground_map", ground_mist_texture);
	m->set_shader_parameter("ground_rect", Vector4(ground_mist_origin.x, ground_mist_origin.y, span, float(GROUND_MIST_N)));
	m->set_shader_parameter("density", ground_mist_density * Math::sqrt(amount));
	m->set_shader_parameter("depth", ground_mist_depth * Math::sqrt(amount));
	m->set_shader_parameter("centre_radius", Vector3(baked_centre.x, baked_centre.y, radius));
	m->set_shader_parameter("drift", ground_mist_drift);
	m->set_shader_parameter("meander", ground_mist_meander);
	m->set_shader_parameter("evolve", ground_mist_time);
	m->set_shader_parameter("wind_dir", w2.length() > 0.05f ? w2.normalized() : Vector2(1.0f, 0.0f));
	// A breath of air frays the top; dead calm leaves it smooth.
	m->set_shader_parameter("wisps", Math::smoothstep(0.2f, 1.2f, float(w2.length())));
	// The fluid is not path traced: under path tracing the banks stay in its patch.
	const bool traced = fog_environment.is_valid() && fog_environment->is_pathtracing_enabled();
	m->set_shader_parameter("near_field", Vector4(ground_mist_near.x, ground_mist_near.z, traced ? 0.0f : ground_mist_near.w, 0.0f));
	{
		const bool valley_on = valley_fog && valley_fog_max > 1.0f && valley_fog_texture.is_valid();
		const Rect2 r = get_map_rect();
		m->set_shader_parameter("valley_on", valley_on);
		m->set_shader_parameter("valley_map", valley_fog_texture);
		m->set_shader_parameter("valley_rect", Vector4(r.position.x, r.position.y, r.size.x, r.size.y));
	}
	{
		const float sun = sun_known ? MAX(cur_sun_sine, 0.0f) * (1.0f - 0.8f * cur_cloud_cover) : 0.3f;
		const float ms = valley_fog_multiple_scatter * (0.2f + 1.5f * sun);
		m->set_shader_parameter("ms_light", Vector3(ms, ms, ms * 1.04f));
	}
	// From under the lowest ground to the deepest bank's wisps over the highest.
	const float bottom = ground_mist_lo - 2.0f;
	const float top = ground_mist_hi + ground_mist_depth * 4.0f * 3.0f * 2.5f + 2.0f;
	const Vector2 c = ground_mist_origin + Vector2(0.5f * span, 0.5f * span);
	ground_mist_volume->set_size(Vector3(span, top - bottom, span));
	ground_mist_volume->set_global_position(Vector3(c.x, 0.5f * (bottom + top), c.y));
}
