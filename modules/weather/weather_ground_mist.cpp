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

#include "core/os/os.h"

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

// It forms over about an hour and goes in about 45 minutes, sooner in a wind. Weather that jumps to its settings (a scene
// that loads at dawn, snap_to_settings) has had its night already: the mist jumps with it, to what those settings hold,
// and again at the first timed update, once every node's _ready() has run: a sun or a clock after the weather in the
// tree isn't posed yet when the weather jumps.
void WeatherMap3D::_update_ground_mist(float p_dt_h) {
	const bool snapped = ground_mist_snap_serial != snap_serial;
	if (snapped && p_dt_h > 0.0f) {
		ground_mist_snap_serial = snap_serial;
	}
	if (snapped) {
		ground_mist_amount = ground_mist ? _ground_mist_target() : 0.0f; // Switched on later, it grows.
		return;
	}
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
// ground), and each texel's hollow: how far it lies under the mean of the ground about 30 m round it. Over lakes and
// deep pools the mist lies on the water (steam fog over the warmer water, and the cold air draining down the same
// valleys); not on the sea, whose surface does not cool through the night (a sea fog is advected, not this). Rivers
// need no water query: their channels are hollows and the mist stands deeper over them than their water.
// The bake runs a few rows a frame into a second grid (the water queries cost about 16 us each, a 512 x 512 grid of
// them seconds) and takes over when done; only the first one runs at once.
void WeatherMap3D::_bake_ground_mist(const Vector3 &p_at, float p_radius) {
	GroundMistBake &bk = ground_mist_bake;
	const int n = GROUND_MIST_N;
	bk.active = true;
	bk.step = 2.0f * p_radius / (n - 1);
	bk.origin = Vector2(p_at.x, p_at.z) - Vector2(p_radius, p_radius);
	bk.at_y = p_at.y;
	bk.row = -GROUND_MIST_WATER_N; // the coarse water rows first
	bk.lo = 1e30f;
	bk.hi = -1e30f;
	bk.g.resize(n * n);
	bk.lake.resize(GROUND_MIST_WATER_N * GROUND_MIST_WATER_N);
	// The first bake runs at once, so without the water (a few hundred milliseconds of queries; the terrain's sea may
	// not be known yet either); a second one with it follows over the next frames.
	bk.water = ground_mist_texture.is_valid();
}

bool WeatherMap3D::_step_ground_mist_bake(uint64_t p_budget_usec) {
	GroundMistBake &bk = ground_mist_bake;
	if (!bk.active) {
		return false;
	}
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	const int n = GROUND_MIST_N;
	const int cn = GROUND_MIST_WATER_N;
	const int per = n / cn; // texels a coarse water cell
	const WorldGround *wg = WorldContracts::ground();
	const bool contract = wg && (wg->has_provider() || wg->get_script_instance());
	const WorldWater *ww = bk.water ? WorldContracts::water() : nullptr;
	if (ww && !ww->has_provider()) {
		ww = nullptr;
	}
	const float sea = terrain_wind.valid && terrain_wind.floor > -1.0e8f ? terrain_wind.floor : -Math::INF;
	auto ground = [&](float p_x, float p_z) {
		const Vector3 p(p_x, bk.at_y + 50.0f, p_z);
		float y = contract ? wg->height_at(p) : (terrain_wind.valid ? get_terrain_ground_at(p) : ground_height);
		return Math::is_finite(y) ? y : ground_height;
	};
	auto water = [&](float p_x, float p_y, float p_z) {
		const float wy = ww->height_at(Vector3(p_x, p_y + 0.5f, p_z));
		return Math::is_finite(wy) && wy > p_y && wy > sea + 0.5f ? wy : -Math::INF;
	};
	while (bk.row < n) {
		if (bk.row < 0) {
			// A coarse row: water over 2 m deep at the cell's centre marks a lake (or a deep pool).
			const int cz = bk.row + cn;
			for (int cx = 0; cx < cn; cx++) {
				bool lake = false;
				if (ww) {
					const float x = bk.origin.x + (cx * per + 0.5f * per) * bk.step;
					const float z = bk.origin.y + (cz * per + 0.5f * per) * bk.step;
					const float y = ground(x, z);
					lake = water(x, y, z) > y + 2.0f;
				}
				bk.lake[cz * cn + cx] = lake ? 1 : 0;
			}
		} else {
			const int z = bk.row;
			const int cz = z / per;
			for (int x = 0; x < n; x++) {
				const float px = bk.origin.x + x * bk.step;
				const float pz = bk.origin.y + z * bk.step;
				float y = ground(px, pz);
				if (ww) {
					// Each texel by its own query only in and next to a lake's cells.
					const int cx = x / per;
					bool near = false;
					for (int dz = -1; dz <= 1 && !near; dz++) {
						for (int dx = -1; dx <= 1 && !near; dx++) {
							const int ax = cx + dx, az = cz + dz;
							near = ax >= 0 && az >= 0 && ax < cn && az < cn && bk.lake[az * cn + ax];
						}
					}
					if (near) {
						y = MAX(y, water(px, y, pz));
					}
				}
				bk.g[z * n + x] = y;
				bk.lo = MIN(bk.lo, y);
				bk.hi = MAX(bk.hi, y);
			}
		}
		bk.row++;
		if (bk.row < n && OS::get_singleton()->get_ticks_usec() - t0 > p_budget_usec) {
			return false;
		}
	}
	// Done: the hollows (box mean by a summed-area table) and the texture.
	bk.active = false;
	ground_mist_watered = bk.water;
	ground_mist_step = bk.step;
	ground_mist_origin = bk.origin;
	ground_mist_lo = bk.lo;
	ground_mist_hi = bk.hi;
	const LocalVector<float> &g = bk.g;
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
			// The cold air drains off slopes as a katabatic flow (a metre or two a second) and pools on the flat and
			// in the hollows (Whiteman 2000), where the air is still enough for fog (Price 2019): the layer thins
			// from 6 to 19 degrees (a grade of 0.1 to 0.35; no measured fog-slope limit found, the drainage onset).
			const float gx = (g[z * n + MIN(x + 1, n - 1)] - g[z * n + MAX(x - 1, 0)]) / (float(MIN(x + 1, n - 1) - MAX(x - 1, 0)) * ground_mist_step);
			const float gz = (g[MIN(z + 1, n - 1) * n + x] - g[MAX(z - 1, 0) * n + x]) / (float(MIN(z + 1, n - 1) - MAX(z - 1, 0)) * ground_mist_step);
			const float flat = 1.0f - Math::smoothstep(0.1f, 0.35f, Math::sqrt(gx * gx + gz * gz));
			// The depth's factor: half as much again per metre of hollow (to four times), on the flat.
			const float factor = (1.0f + 0.5f * MIN(hollow, 6.0f)) * flat;
			ground_mist_ground[i * 2 + 0] = g[i];
			ground_mist_ground[i * 2 + 1] = factor;
			b[i * 2 + 0] = g[i];
			b[i * 2 + 1] = factor;
		}
	}
	Ref<Image> img = Image::create_from_data(n, n, false, Image::FORMAT_RGF, bytes);
	if (ground_mist_texture.is_valid() && ground_mist_texture->get_width() == n) {
		ground_mist_texture->update(img);
	} else {
		ground_mist_texture = ImageTexture::create_from_image(img);
	}
	return true;
}

Vector2 WeatherMap3D::_ground_mist_ground_at(const Vector3 &p_position) const {
	const int n = GROUND_MIST_N;
	if (ground_mist_ground.size() != uint32_t(n * n * 2) || ground_mist_step <= 0.0f) {
		return Vector2(terrain_wind.valid ? get_terrain_ground_at(p_position) : ground_height, 1.0f);
	}
	const float fx = (p_position.x - ground_mist_origin.x) / ground_mist_step;
	const float fz = (p_position.z - ground_mist_origin.y) / ground_mist_step;
	if (fx < 0.0f || fz < 0.0f || fx > float(n - 1) || fz > float(n - 1)) {
		return Vector2(terrain_wind.valid ? get_terrain_ground_at(p_position) : ground_height, 1.0f);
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

// The mean top: the depth times the grid's factor (hollows and slopes, _step_ground_mist_bake), the amount's square
// root (a forming mist deepens and thickens together).
float WeatherMap3D::get_ground_mist_depth_at(Vector3 p_position) const {
	const float amount = _ground_mist_effective_amount();
	if (amount <= 0.0f) {
		return 0.0f;
	}
	return ground_mist_depth * Math::sqrt(amount) * _ground_mist_ground_at(p_position).y;
}

float WeatherMap3D::get_ground_mist_at(Vector3 p_position) const {
	const float amount = _ground_mist_effective_amount();
	if (amount <= 0.0f) {
		return 0.0f;
	}
	const Vector2 gh = _ground_mist_ground_at(p_position);
	const float top = ground_mist_depth * Math::sqrt(amount) * gh.y;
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
uniform float ms_gain = 1.0;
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
	// The edges fray at the smaller scales the stable layer carries (its submeso motions reach down to about 10 m, its
	// turbulence below): the banks' outline is warped by up to 8 m at 15 m and roughened by a third octave at 6 m,
	// the octaves' weights keeping the field's variance (so the two constants above still hold).
	vec2 q = p.xz - drift;
	vec2 qw = q - meander + 8.0 * vec2(mist_noise(vec3(q / 15.0, evolve / 30.0 + 3.1)) - 0.5, mist_noise(vec3(q / 15.0 + 17.7, evolve / 30.0 + 5.9)) - 0.5) * 2.0;
	float n = 0.5 + 0.644 * (mist_noise(vec3(q / 60.0, evolve / 120.0)) - 0.5) + 0.322 * (mist_noise(vec3(qw / 20.0, evolve / 40.0 + 7.3)) - 0.5) + 0.161 * (mist_noise(vec3(qw / 6.0, evolve / 12.0 + 2.2)) - 0.5);
	float bank = max(exp(1.3 * 0.9 * (n - 0.5) * 6.0 - 0.526) - 0.4, 0.0) / 0.664;
	// The lognormal sets where the mist lies, not how high: a shallow fog lies under the surface inversion that
	// cooled it (Stull 1988), so a bank is flat topped (no measured profile of bank tops found), rising over its edge
	// (bank 0 to 0.8) to 0.75 of its depth and to 1.25 where the field is four times its mean; 0.452 keeps the mean
	// depth. The field's tail reaches 8 times its mean (99th percentile): cones the froxels hid and the per-pixel march
	// showed. Constants checked in numpy over this noise.
	float top = depth * gh.y * smoothstep(0.0, 0.8, bank) * (0.75 + 0.5 * clamp(bank / 4.0, 0.0, 1.0)) / 0.452;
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
	// Droplets scatter white (single-scatter albedo near 1). The light scattered many times inside (optical depths of a
	// few) is the froxel's own light (sun through its shadows, sky, GI) carried on by further octaves, as the valley fog
	// adds it: a gain on the albedo, so it can never outshine what lights it.
	ALBEDO = vec3(1.0 + ms_gain);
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
		const bool first = ground_mist_texture.is_null();
		if (!ground_mist_bake.active && (first || !ground_mist_watered || Math::abs(baked - radius) > 0.1f * radius || Vector2(p_at.x, p_at.z).distance_to(baked_centre) > 0.125f * radius)) {
			_bake_ground_mist(p_at, radius);
		}
		// The first bake at once (nothing to draw yet), then about 2 ms a frame.
		_step_ground_mist_bake(first ? UINT64_MAX : 2000);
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
	m->set_shader_parameter("ms_gain", valley_fog_multiple_scatter * VALLEY_FOG_MS_OCTAVES);
	// From under the lowest ground to the deepest bank's wisps over the highest.
	const float bottom = ground_mist_lo - 2.0f;
	const float top = ground_mist_hi + ground_mist_depth * 4.0f * 3.0f * 2.5f + 2.0f;
	const Vector2 c = ground_mist_origin + Vector2(0.5f * span, 0.5f * span);
	ground_mist_volume->set_size(Vector3(span, top - bottom, span));
	ground_mist_volume->set_pixel_distance(ground_mist_pixel_distance);
	ground_mist_volume->set_global_position(Vector3(c.x, 0.5f * (bottom + top), c.y));
}
