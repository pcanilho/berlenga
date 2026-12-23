/**************************************************************************/
/*  weather_haze.cpp                                                      */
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

// Haze from falling and blowing precipitation (docs/ideas/weather.md, "Precipitation haze"). The
// sources' extinction is split the way Unreal splits its fog: a uniform part into the environment's
// exponential fog, coloured by the sky (aerial perspective), for the distance; and each layer near
// the ground into a FogVolume, which the froxel volumetric fog lights with the sun, its shadows and
// the ambient light (Wronski 2014). The path tracer reads both: the exponential fog on every
// segment, the froxels on camera segments.

#include "weather_map_3d.h"
#include "weather_sky_material.h"

#include "core/config/engine.h"
#include "core/object/worker_thread_pool.h"
#include "scene/3d/fog_volume.h"
#include "scene/resources/3d/fog_material.h"
#include "scene/resources/environment.h"
#include "scene/resources/image_texture.h"

float WeatherMap3D::_haze_weight(const HazeSource &p_source, const Vector3 &p_position) const {
	if (p_source.radius <= 0.0f) {
		return 1.0f;
	}
	const float d = Vector2(p_position.x - p_source.centre.x, p_position.z - p_source.centre.z).length();
	return 1.0f - Math::smoothstep(0.7f * p_source.radius, p_source.radius, d);
}

void WeatherMap3D::set_precipitation_extinction(Object *p_source, float p_sigma, float p_height_scale, float p_albedo, Vector3 p_centre, float p_radius, float p_fall_speed) {
	ERR_FAIL_NULL(p_source);
	const ObjectID id = p_source->get_instance_id();
	HazeSource *s = nullptr;
	for (HazeSource &h : haze_sources) {
		if (h.source == id) {
			s = &h;
		}
	}
	if (!s) {
		haze_sources.push_back(HazeSource());
		s = &haze_sources[haze_sources.size() - 1];
		s->source = id;
	}
	s->sigma = MAX(p_sigma, 0.0f);
	s->height_scale = p_height_scale;
	s->albedo = CLAMP(p_albedo, 0.0f, 1.0f);
	s->centre = p_centre;
	s->radius = p_radius;
	s->fall_speed = MAX(p_fall_speed, 0.0f);
	if (s->radius > 0.0f && s->height_scale > 0.0f) {
		const float step = 2.0f * s->radius / (HAZE_GROUND_N - 1);
		const Vector2 c(s->ground_origin.x + 0.5f * s->ground_step * (HAZE_GROUND_N - 1), s->ground_origin.y + 0.5f * s->ground_step * (HAZE_GROUND_N - 1));
		if (s->ground.is_empty() || Math::abs(step - s->ground_step) > 1e-3f * step || Vector2(p_centre.x, p_centre.z).distance_to(c) > step) {
			_bake_haze_ground(*s);
		}
	} else {
		s->ground.clear();
	}
	applied_haze = -1.0f;
	if (is_inside_tree()) {
		_apply_haze();
	}
}

void WeatherMap3D::clear_precipitation_extinction(Object *p_source) {
	ERR_FAIL_NULL(p_source);
	const ObjectID id = p_source->get_instance_id();
	for (uint32_t i = 0; i < haze_sources.size(); i++) {
		if (haze_sources[i].source == id) {
			if (haze_sources[i].volume) {
				haze_sources[i].volume->queue_free();
			}
			haze_sources.remove_at(i);
			break;
		}
	}
	applied_haze = -1.0f;
	if (is_inside_tree()) {
		_apply_haze();
	}
}

// Where a layer's density starts to fall off: a source with an area (radius > 0) sets it with
// its centre's height (the ground under it, which follows the terrain), otherwise ground_height.
float WeatherMap3D::_haze_base(const HazeSource &p_source) const {
	return p_source.radius > 0.0f ? p_source.centre.y : ground_height;
}

// The ground under a local layer, on a grid over its area: a layer set at one base height would stand as a bank as
// deep as the fall of the ground downhill of its centre, and be buried uphill. WorldGround.height_at (the drawn
// surface; the first static surface where there is no ground), else the terrain the weather sees.
void WeatherMap3D::_bake_haze_ground(HazeSource &p_source) {
	const int n = HAZE_GROUND_N;
	p_source.ground_step = 2.0f * p_source.radius / (n - 1);
	p_source.ground_origin = Vector2(p_source.centre.x, p_source.centre.z) - Vector2(p_source.radius, p_source.radius);
	p_source.ground.resize(n * n);
	const WorldGround *wg = WorldContracts::ground();
	const bool contract = wg && (wg->has_provider() || wg->get_script_instance());
	float lo = 1e30f;
	float hi = -1e30f;
	for (int z = 0; z < n; z++) {
		for (int x = 0; x < n; x++) {
			const Vector3 p(p_source.ground_origin.x + x * p_source.ground_step, p_source.centre.y + 50.0f, p_source.ground_origin.y + z * p_source.ground_step);
			// With no ground and no terrain under the map, the centre's height (a layer on a mountain stays on it).
			float g = contract ? wg->height_at(p) : (terrain_wind.valid ? get_terrain_ground_at(p) : p_source.centre.y);
			if (!Math::is_finite(g)) {
				g = p_source.centre.y;
			}
			p_source.ground[z * n + x] = g;
			lo = MIN(lo, g);
			hi = MAX(hi, g);
		}
	}
	p_source.ground_min = lo;
	p_source.ground_max = hi;
	Ref<Image> img = Image::create_empty(n, n, false, Image::FORMAT_RF);
	for (int z = 0; z < n; z++) {
		for (int x = 0; x < n; x++) {
			img->set_pixel(x, z, Color(p_source.ground[z * n + x], 0, 0));
		}
	}
	if (p_source.ground_texture.is_valid() && p_source.ground_texture->get_width() == n) {
		p_source.ground_texture->update(img);
	} else {
		p_source.ground_texture = ImageTexture::create_from_image(img);
	}
}

float WeatherMap3D::_haze_ground_at(const HazeSource &p_source, const Vector3 &p_position) const {
	const int n = HAZE_GROUND_N;
	if (p_source.ground.size() != uint32_t(n * n) || p_source.ground_step <= 0.0f) {
		return _haze_base(p_source);
	}
	const float fx = CLAMP((p_position.x - p_source.ground_origin.x) / p_source.ground_step, 0.0f, float(n - 1));
	const float fz = CLAMP((p_position.z - p_source.ground_origin.y) / p_source.ground_step, 0.0f, float(n - 1));
	const int x0 = MIN(int(fx), n - 2);
	const int z0 = MIN(int(fz), n - 2);
	const float tx = fx - x0;
	const float tz = fz - z0;
	const float *g = p_source.ground.ptr();
	const float a = Math::lerp(g[z0 * n + x0], g[z0 * n + x0 + 1], tx);
	const float b = Math::lerp(g[(z0 + 1) * n + x0], g[(z0 + 1) * n + x0 + 1], tx);
	return Math::lerp(a, b, tz);
}

float WeatherMap3D::get_precipitation_extinction_at(Vector3 p_position) const {
	float sigma = 0.0f;
	for (const HazeSource &h : haze_sources) {
		float s = h.sigma * _haze_weight(h, p_position);
		if (h.height_scale > 0.0f) {
			s *= Math::exp(-MAX(p_position.y - _haze_ground_at(h, p_position), 0.0f) / h.height_scale);
		}
		sigma += s;
	}
	return sigma;
}

void WeatherMap3D::set_drive_environment_fog(bool p_enabled) {
	if (drive_environment_fog == p_enabled) {
		return;
	}
	drive_environment_fog = p_enabled;
	if (!p_enabled) {
		_restore_fog();
	}
	applied_haze = -1.0f;
}

// The aerosol as a traced medium for the path tracer (render_raytracing.cpp reads these globals): extinction at the
// base, albedo, scale height and base height, and how far rays that reach the sky carry it (the froxels' reach,
// where the sky's own aerosol starts). Extinction 0: none.
void WeatherMap3D::_apply_traced_haze(const Vector4 &p_medium, float p_reach) {
	if (p_medium == applied_traced_haze && p_reach == applied_traced_reach) {
		return;
	}
	applied_traced_haze = p_medium;
	applied_traced_reach = p_reach;
	_set_global("weather_haze_medium", p_medium, RSE::GLOBAL_VAR_TYPE_VEC4);
	_set_global("weather_haze_reach", p_reach, RSE::GLOBAL_VAR_TYPE_FLOAT);
}

void WeatherMap3D::set_traced_haze(bool p_enabled) {
	traced_haze = p_enabled;
	applied_haze = -1.0f;
}

void WeatherMap3D::_restore_fog() {
	if (applied_traced_haze.x > 0.0f) {
		_apply_traced_haze(Vector4(), 0.0f);
	}
	for (HazeSource &h : haze_sources) {
		if (h.volume) {
			h.volume->queue_free();
			h.volume = nullptr;
		}
	}
	_apply_valley_fog(false);
	_apply_ground_mist(false, Vector3(), 0.0f, 0.0f);
	if (fog_environment.is_valid() && fog_base.saved) {
		fog_environment->set_fog_enabled(fog_base.fog_enabled);
		fog_environment->set_fog_density(fog_base.fog_density);
		fog_environment->set_fog_aerial_perspective(fog_base.aerial_perspective);
		fog_environment->set_volumetric_fog_enabled(fog_base.volumetric_enabled);
		fog_environment->set_volumetric_fog_density(fog_base.volumetric_density);
		fog_environment->set_volumetric_fog_length(fog_base.volumetric_length);
		fog_environment->set_volumetric_fog_ambient_inject(fog_base.volumetric_ambient_inject);
		fog_environment->set_volumetric_fog_anisotropy(fog_base.volumetric_anisotropy);
		fog_environment->set_volumetric_fog_ground_ambient(fog_base.volumetric_ground_ambient);
		fog_environment->set_fog_height(fog_base.height);
		fog_environment->set_fog_height_density(fog_base.height_density);
		fog_environment->set_fog_height_falloff(fog_base.height_falloff);
		fog_environment->set_fog_height_start(fog_base.height_start);
	}
	fog_base.saved = false;
	applied_height_fog = Vector4(-1.0f, 0.0f, 0.0f, 0.0f);
	fog_environment.unref();
	applied_haze = -1.0f;
	_apply_sky_aerosol(0.0f, 0.0f);
}

void WeatherMap3D::_apply_sky_aerosol(float p_extinction, float p_from) {
	const Vector2 state(p_extinction, p_from);
	if (state == applied_sky_aerosol) {
		return;
	}
	Ref<WeatherSkyMaterial> sky_material = WeatherSkyMaterial::find_for(this);
	if (sky_material.is_null()) {
		return;
	}
	// The fires' smoke share of it: the sky takes the sun through the smoke by colour (SkyClock), not grey. Dust's
	// share is nearly grey in extinction, so it goes in the albedo (0.92 at 550 nm) and the height (the dust layer's
	// top where the map follows) instead.
	const float dust = _dust_sigma();
	const float smoke = MAX(_smoke_sigma() - dust, 0.0f);
	const float dust_share = p_extinction > 0.0f ? MIN(dust / p_extinction, 1.0f) : 0.0f;
	const float height = Math::lerp(haze_height, MAX(haze_height, get_dust_top_at(_follow_position())), dust_share);
	sky_material->set_aerosol(p_extinction, Math::lerp(0.9f, 0.92f, dust_share), height, p_from, p_extinction > 0.0f ? MIN(smoke / p_extinction, 1.0f) : 0.0f);
	applied_sky_aerosol = state;
}

void WeatherMap3D::_apply_haze() {
	if (!drive_environment_fog || Engine::get_singleton()->is_editor_hint() || active != this) {
		return;
	}
	_update_aerosol();
	// Drop sources that were freed without clearing.
	for (int i = int(haze_sources.size()) - 1; i >= 0; i--) {
		if (!ObjectDB::get_instance(haze_sources[i].source)) {
			if (haze_sources[i].volume) {
				haze_sources[i].volume->queue_free();
			}
			haze_sources.remove_at(i);
			applied_haze = -1.0f;
		}
	}
	const bool valley_active = valley_fog && valley_fog_max > 1.0f && valley_fog_density > 0.0f && valley_fog_texture.is_valid();
	const bool mist_active = ground_mist && _ground_mist_effective_amount() > 0.01f && ground_mist_density > 0.0f && ground_mist_depth > 0.0f;
	if (haze_sources.is_empty() && !valley_active && !mist_active) {
		if (fog_base.saved) {
			_restore_fog();
		}
		return;
	}
	Ref<Environment> env = WeatherSkyMaterial::find_environment(this);
	if (env.is_null()) {
		return;
	}
	if (env != fog_environment) {
		_restore_fog();
		fog_environment = env;
	}
	if (!fog_base.saved) {
		fog_base.fog_enabled = env->is_fog_enabled();
		fog_base.fog_density = env->get_fog_density();
		fog_base.aerial_perspective = env->get_fog_aerial_perspective();
		fog_base.volumetric_enabled = env->is_volumetric_fog_enabled();
		fog_base.volumetric_density = env->get_volumetric_fog_density();
		fog_base.volumetric_length = env->get_volumetric_fog_length();
		fog_base.volumetric_ambient_inject = env->get_volumetric_fog_ambient_inject();
		fog_base.volumetric_anisotropy = env->get_volumetric_fog_anisotropy();
		fog_base.volumetric_ground_ambient = env->is_volumetric_fog_ground_ambient();
		fog_base.height = env->get_fog_height();
		fog_base.height_density = env->get_fog_height_density();
		fog_base.height_falloff = env->get_fog_height_falloff();
		fog_base.height_start = env->get_fog_height_start();
		fog_base.saved = true;
	}

	// The uniform part at the camera, for the distance. Falling rain and snow keep CURTAIN_KEEP of theirs there; the
	// rest is drawn in curtains near the camera (_apply_curtains()), its mean the same.
	const Vector3 at = _follow_position();
	// Without froxels (Mobile's default, Compatibility) nothing draws the near parts, so the exponential fog and the
	// sky take the whole of it from the camera on: the rain unsplit, the aerosol at the camera's height, the ground
	// layers' height fog and the sky's air from zero.
	const bool froxels = FogVolume::is_drawn_by_renderer();
	float uniform = 0.0f;
	bool layers = valley_active || mist_active;
	float curtain_sigma = 0.0f;
	float curtain_albedo = 0.0f;
	float curtain_fall = 0.0f;
	constexpr float CURTAIN_KEEP = 0.4f;
	for (const HazeSource &h : haze_sources) {
		if (h.height_scale > 0.0f) {
			layers = layers || h.sigma > 0.0f;
			if (!froxels && h.source == get_instance_id()) {
				uniform += h.sigma * Math::exp(-MAX(at.y - _haze_base(h), 0.0f) / h.height_scale);
			}
		} else if (froxels && rain_curtains && h.fall_speed > 0.0f && h.radius <= 0.0f) {
			const float s = h.sigma * (1.0f - CURTAIN_KEEP);
			uniform += h.sigma * CURTAIN_KEEP;
			curtain_sigma += s;
			curtain_albedo += s * h.albedo;
			curtain_fall += s * h.fall_speed;
		} else {
			uniform += h.sigma * _haze_weight(h, at);
		}
	}
	if (curtain_sigma > 0.0f) {
		curtain_albedo /= curtain_sigma;
		curtain_fall /= curtain_sigma;
		layers = true;
	}
	// The map-wide layers past the froxels' reach (docs/ideas/height-fog.md): the froxels end at their length, and
	// past it a ground layer used to stop, the far ground clear under a mist that hid the near. The environment's
	// exponential height fog (Wenzel 2007; Unreal's Exponential Height Fog) takes them from that length on, integrated
	// along the ray: thin near the camera, thick toward the horizon. Their densities at one base (sigma-weighted)
	// with a sigma-weighted scale height (the column kept). The aerosol stays out: its scale height (the boundary layer,
	// about a kilometre) is far from the ground layers' metres, and one exponential cannot hold both; the sky carries
	// it past the froxels, and under path tracing it is traced to every hit. Only when the project has no height fog
	// of its own.
	float height_d0 = 0.0f;
	float height_base = 0.0f;
	float height_scale = 0.0f;
	if (far_layers && fog_base.height_density == 0.0f && fog_base.height_falloff == 0.0f) {
		float weight = 0.0f;
		for (const HazeSource &h : haze_sources) {
			if (h.height_scale <= 0.0f || h.sigma <= 0.0f || h.radius > 0.0f || h.source == get_instance_id()) {
				continue;
			}
			weight += h.sigma;
			height_base += h.sigma * _haze_base(h);
			height_scale += h.sigma * h.height_scale;
		}
		if (weight > 0.0f) {
			height_base /= weight;
			height_scale /= weight;
			for (const HazeSource &h : haze_sources) {
				if (h.height_scale <= 0.0f || h.sigma <= 0.0f || h.radius > 0.0f || h.source == get_instance_id()) {
					continue;
				}
				height_d0 += h.sigma * Math::exp(CLAMP((_haze_base(h) - height_base) / h.height_scale, -80.0f, 30.0f));
			}
		}
		// The ground mist's mean past its banks: a layer of its density as deep as its mean top has the column of an
		// exponential layer of that density at the ground and that scale height, on the ground under the camera. One
		// base height for the whole view only holds over level ground: over relief many times the layer's depth (a
		// hollow far below would fill solid, a hill stand clear) it stops at the froxels instead.
		const float relief = ground_mist_hi - ground_mist_lo;
		const float mist_scale = MAX(ground_mist_depth * Math::sqrt(_ground_mist_effective_amount()), 0.1f);
		const float level = 1.0f - Math::smoothstep(4.0f * mist_scale, 12.0f * mist_scale, relief);
		if (mist_active && level > 0.0f) {
			const float amount = Math::sqrt(_ground_mist_effective_amount());
			const float sigma = ground_mist_density * amount * level;
			const float scale = mist_scale;
			const float base = _ground_mist_ground_at(at).x;
			if (height_d0 > 0.0f) {
				// Both at the existing base: the mist's density there.
				height_d0 += sigma * Math::exp(CLAMP((base - height_base) / scale, -80.0f, 30.0f));
				height_scale = (weight * height_scale + sigma * scale) / (weight + sigma);
			} else {
				height_d0 = sigma;
				height_base = base;
				height_scale = scale;
			}
		}
	}
	const bool height_fog = height_d0 > 0.0f;
	if (height_fog && !fog_base.fog_enabled && !env->is_fog_enabled()) {
		applied_haze = -1.0f; // Turn the fog on below, at the layers' own density only.
	}
	if (Math::abs(uniform - applied_haze) > 1e-6f) {
		// The environment's own density only counts when its fog was on (Environment's default
		// density, 0.01 /m, is there whether or not fog is).
		const float base = fog_base.fog_enabled ? fog_base.fog_density : 0.0f;
		const float total = base + uniform;
		env->set_fog_enabled(fog_base.fog_enabled || uniform > 0.0f || height_fog);
		env->set_fog_density(total);
		// Precipitation scatters the sky's light back (albedo near 1): the fog takes the sky's colour
		// for its share of the extinction.
		const float share = total > 0.0f ? uniform / total : 0.0f;
		env->set_fog_aerial_perspective(fog_base.fog_enabled ? Math::lerp(fog_base.aerial_perspective, 1.0f, share) : 1.0f);
		applied_haze = uniform;
	}
	if (!height_fog && !fog_base.fog_enabled && uniform <= 0.0f && env->is_fog_enabled()) {
		env->set_fog_enabled(false);
	}
	env->set_volumetric_fog_enabled(fog_base.volumetric_enabled || (layers && froxels));
	// Turned on only for the layers: the environment's own volumetric density (0.05 /m by default)
	// would fill the air everywhere, so it stays at zero.
	// Its 64 m default reach would also cut the layer off a little way from the camera; 300 m covers
	// a raised camera looking down on the ground.
	// The aerosol haze is thin (a few 1e-4 /m): its shafts build up over a kilometre or more of air, so the froxels
	// reach 1.5 km while it is on (their depth slices still crowd near the camera).
	if (!fog_base.volumetric_enabled) {
		env->set_volumetric_fog_density(0.0f);
		env->set_volumetric_fog_length(MAX(fog_base.volumetric_length, aerosol_haze ? 1500.0f : 300.0f));
		// Aerosol scatters strongly forward (Henyey-Greenstein g about 0.6 to 0.7 for continental haze,
		// d'Almeida et al. 1991), which is what makes the air glow and the shafts show toward the sun.
		// Falling rain and snow are as forward or more, so the layers share it.
		env->set_volumetric_fog_anisotropy(aerosol_haze ? 0.6f : fog_base.volumetric_anisotropy);
	}
	const float froxel_reach = froxels && env->is_volumetric_fog_enabled() ? env->get_volumetric_fog_length() : 0.0f;
	// The aerosol past the froxels' reach, in the sky's air (its shafts across the sky, its haze at the horizon).
	_apply_sky_aerosol(aerosol_haze && applied_aerosol > 0.0f ? applied_aerosol : 0.0f, froxel_reach);
	{
		const Vector4 hf = height_fog ? Vector4(height_d0, height_base, 1.0f / height_scale, froxel_reach) : Vector4(0.0f, fog_base.height, fog_base.height_falloff, fog_base.height_start);
		if (hf != applied_height_fog) {
			env->set_fog_height(height_fog ? hf.y : fog_base.height);
			env->set_fog_height_density(height_fog ? hf.x : fog_base.height_density);
			env->set_fog_height_falloff(hf.z);
			env->set_fog_height_start(hf.w);
			applied_height_fog = hf;
		}
	}
	// Falling and blowing snow is lit mostly by the sky (single-scatter albedo about 0.97), so the
	// layers take the ambient light in full unless the project set its own share.
	if (fog_base.volumetric_ambient_inject <= 0.0f) {
		env->set_volumetric_fog_ambient_inject(layers ? 1.0f : 0.0f);
	}
	// And the ground's light under them (the sky's lower hemisphere, which this map's sky draws as the ground near it,
	// atmo_near_ground): the haze over sunlit snow is lit from below as much as from above, as the traced medium is.
	if (!env->is_volumetric_fog_ground_ambient()) {
		env->set_volumetric_fog_ground_ambient(true);
	}

	// Each layer near the ground: a FogVolume over its area (or the map), density falling as
	// exp(-(y - ground) / H). FogMaterial falls as exp2(-falloff y), so falloff = 1 / (H ln 2).
	// Under path tracing the aerosol (this map's own source) is traced as a medium instead: its volume is hidden
	// and the path tracer draws free flights through it (pixel-sharp shafts, haze on every bounce).
	const bool traced = traced_haze && env->is_pathtracing_enabled();
	Vector4 traced_medium;
	for (HazeSource &h : haze_sources) {
		if (traced && h.source == get_instance_id() && h.height_scale > 0.0f && h.sigma > 0.0f) {
			traced_medium = Vector4(h.sigma, h.albedo, h.height_scale, _haze_base(h));
			if (h.volume) {
				h.volume->queue_free();
				h.volume = nullptr;
			}
			continue;
		}
		if (h.height_scale <= 0.0f || h.sigma <= 0.0f) {
			if (h.volume) {
				h.volume->queue_free();
				h.volume = nullptr;
			}
			continue;
		}
		const bool follow = h.radius > 0.0f && !h.ground.is_empty() && h.ground_texture.is_valid();
		if (h.volume && follow != h.follow_material.is_valid()) {
			h.volume->queue_free();
			h.volume = nullptr;
		}
		if (!follow) {
			h.follow_material.unref();
		}
		if (follow) {
			_apply_follow_layer(h, float(get_physics_process_delta_time()));
			continue;
		}
		if (!h.volume) {
			h.material.instantiate();
			h.volume = memnew(FogVolume);
			h.volume->set_shape(RSE::FOG_VOLUME_SHAPE_BOX);
			h.volume->set_material(h.material);
			h.volume->set_as_top_level(true);
			add_child(h.volume, false, INTERNAL_MODE_BACK);
		}
		h.material->set_density(h.sigma);
		h.material->set_albedo(Color(h.albedo, h.albedo, h.albedo));
		h.material->set_height_falloff(1.0f / (h.height_scale * Math::LN2));
		// FogMaterial's edge fade is pow(clamp(-2 SDF / smallest side, 0, 1), edge_fade): a ramp across the whole
		// half-box, not a band at its edge. A local source keeps it (its soft round fall-off). A map-wide layer is
		// uniform across the map (get_precipitation_extinction_at()) and its box follows the camera, so the ramp only
		// thinned the air with distance: a quarter less at the froxels' 1.5 km reach in a 4 km box, and the raster
		// haze scattered a fifth less sunlight than the traced medium (which follows the contract). Its box now
		// reaches past four times the froxels' reach, so its edge is never in view, with a fade of 1% at the reach.
		const bool local = h.radius > 0.0f;
		h.material->set_edge_fade(local ? 0.25f : 0.01f);
		const float width = local ? 2.0f * h.radius : MAX(extent, 4.0f * env->get_volumetric_fog_length());
		// The box is centred on its origin, which sets the fall-off's base (_haze_base()), so it
		// reaches 8 H above the ground and as far below, where nothing is seen.
		const float height = 16.0f * h.height_scale;
		const Vector3 centre = local ? h.centre : at;
		h.volume->set_size(Vector3(width, height, width));
		h.volume->set_global_position(Vector3(centre.x, _haze_base(h), centre.z));
	}
	_apply_traced_haze(traced_medium, traced_medium.x > 0.0f ? froxel_reach : 0.0f);
	_apply_valley_fog(valley_active);
	_apply_ground_mist(mist_active, at, env->get_volumetric_fog_length(), float(get_physics_process_delta_time()));
	_apply_curtains(curtain_sigma, curtain_albedo, curtain_fall, get_rainfall_at(at) + get_snowfall_at(at), at, env->get_volumetric_fog_length(), float(get_physics_process_delta_time()));
}

// Rain and snow fall in curtains (docs/ideas/engine-gaps-from-game.md, C): under a storm the heavier rain falls in
// sheets some metres to tens of metres across that the wind carries along as a frozen pattern (Taylor's hypothesis),
// slanted downwind as the drops fall, and rain intensity is lognormal over space (Kedem and Chiu 1987). Drawn into the
// froxel fog (Wronski 2014; Hillaire 2015) as a FogVolume round the camera: the precipitation's own extinction
// (CURTAIN_KEEP of it stays even, in the exponential fog) times the weather's rain field (its storm cells) over the
// rain at the camera, times a lognormal of two octaves of value noise drawn out upright into shafts, its mean 1 (the
// constant fitted over the noise's own spread), so the haze moves, not grows. The path tracer reads the froxels on
// its camera rays. Off (rain_curtains) or with no falling precipitation, the haze is even as before.
// A local layer over the terrain (_bake_haze_ground()): sigma exp(-(y - ground) / H) over the ground under each point,
// fading out over the outer 30% of its radius as get_precipitation_extinction_at(). Air near the ground in a wind is
// not a smooth sheet: the turbulence sweeps the suspended drops and grains into streaks along the wind that ride it
// (sweeps and ejections over a canopy, Raupach et al. 1996; blown sand's and snow's streamers, Baas and Sherman 2005), so the
// density is spread by a lognormal over noise stretched downwind, its mean kept, the pattern drifting with the wind
// near the ground.
static const char *HAZE_FOLLOW_SHADER = R"(shader_type fog;
uniform sampler2D ground_map : filter_linear, repeat_disable;
uniform vec4 ground_rect; // origin x, z; span from the first texel centre to the last; texels
uniform float density;
uniform float inv_height;
uniform float albedo;
uniform vec3 centre_radius;
uniform vec3 drift;
uniform vec2 wind_dir = vec2(1.0, 0.0);
uniform float streaks = 1.0;
uniform float layer_height = 1.0;

float follow_hash(ivec3 c) {
	uint h = (uint(c.x) * 73856093u) ^ (uint(c.y) * 19349663u) ^ (uint(c.z) * 83492791u);
	h ^= h >> 16u;
	h *= 0x7feb352du;
	h ^= h >> 15u;
	h *= 0x846ca68bu;
	h ^= h >> 16u;
	return float(h & 0xffffffu) / 16777216.0;
}
float follow_noise(vec3 p) {
	vec3 i = floor(p);
	vec3 f = p - i;
	f = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
	ivec3 c = ivec3(i);
	float x00 = mix(follow_hash(c), follow_hash(c + ivec3(1, 0, 0)), f.x);
	float x10 = mix(follow_hash(c + ivec3(0, 1, 0)), follow_hash(c + ivec3(1, 1, 0)), f.x);
	float x01 = mix(follow_hash(c + ivec3(0, 0, 1)), follow_hash(c + ivec3(1, 0, 1)), f.x);
	float x11 = mix(follow_hash(c + ivec3(0, 1, 1)), follow_hash(c + ivec3(1, 1, 1)), f.x);
	return mix(mix(x00, x10, f.y), mix(x01, x11, f.y), f.z);
}

void fog() {
	vec3 p = WORLD_POSITION;
	vec2 uv = ((p.xz - ground_rect.xy) / ground_rect.z * (ground_rect.w - 1.0) + 0.5) / ground_rect.w;
	float above = p.y - textureLod(ground_map, uv, 0.0).r;
	float d = length(p.xz - centre_radius.xy);
	float e = (1.0 - smoothstep(0.7 * centre_radius.z, centre_radius.z, d)) * step(-2.0, above);
	float l = 1.0;
	if (streaks > 0.0) {
		// Streaks about 8 m along the wind, 2 m across, as tall as the layer.
		vec3 q = p - drift;
		vec3 c = vec3(dot(q.xz, wind_dir) / 8.0, above / max(layer_height, 0.3), dot(q.xz, vec2(-wind_dir.y, wind_dir.x)) / 2.0);
		float n = follow_noise(c) * 0.65 + follow_noise(c * 2.3 + vec3(0.37, 0.11, 0.73)) * 0.35;
		// z's variance is about 0.79 (the curtains'); sigma 0.9, scaled to mean 1.
		l = exp(streaks * 0.9 * (n - 0.5) * 6.0 - streaks * streaks * 0.32);
	}
	DENSITY = density * exp(-max(above, 0.0) * inv_height) * e * l;
	ALBEDO = vec3(albedo);
}
)";

void WeatherMap3D::_apply_follow_layer(HazeSource &p_source, float p_dt) {
	HazeSource &h = p_source;
	if (h.follow_material.is_null()) {
		Ref<Shader> shader;
		shader.instantiate();
		shader->set_code(HAZE_FOLLOW_SHADER);
		h.follow_material.instantiate();
		h.follow_material->set_shader(shader);
	}
	if (!h.volume) {
		h.volume = memnew(FogVolume);
		h.volume->set_shape(RSE::FOG_VOLUME_SHAPE_BOX);
		h.volume->set_material(h.follow_material);
		h.volume->set_as_top_level(true);
		add_child(h.volume, false, INTERNAL_MODE_BACK);
	}
	// The wind near the ground carries the streaks.
	const Vector3 w = get_wind_at(h.centre, 2.0f);
	const Vector2 w2(w.x, w.z);
	h.drift += Vector3(w.x, 0.0f, w.z) * MAX(p_dt, 0.0f);
	const float span = h.ground_step * (HAZE_GROUND_N - 1);
	ShaderMaterial *m = h.follow_material.ptr();
	m->set_shader_parameter("ground_map", h.ground_texture);
	m->set_shader_parameter("ground_rect", Vector4(h.ground_origin.x, h.ground_origin.y, span, float(HAZE_GROUND_N)));
	m->set_shader_parameter("density", h.sigma);
	m->set_shader_parameter("inv_height", 1.0f / h.height_scale);
	m->set_shader_parameter("albedo", h.albedo);
	m->set_shader_parameter("centre_radius", Vector3(h.centre.x, h.centre.z, h.radius));
	m->set_shader_parameter("drift", h.drift);
	m->set_shader_parameter("wind_dir", w2.length() > 0.1f ? w2.normalized() : Vector2(1.0f, 0.0f));
	// Calm air leaves the layer smooth; the streaks come in with the wind (a moderate breeze and up).
	m->set_shader_parameter("streaks", Math::smoothstep(1.0f, 6.0f, float(w2.length())));
	m->set_shader_parameter("layer_height", h.height_scale);
	// From under the lowest ground to eight scale heights over the highest.
	const float bottom = h.ground_min - 2.0f;
	const float top = h.ground_max + 8.0f * h.height_scale;
	h.volume->set_size(Vector3(span, top - bottom, span));
	h.volume->set_global_position(Vector3(h.ground_origin.x + 0.5f * span, 0.5f * (bottom + top), h.ground_origin.y + 0.5f * span));
}

void WeatherMap3D::_apply_curtains(float p_sigma, float p_albedo, float p_fall, float p_rain_ref, const Vector3 &p_at, float p_reach, float p_dt) {
	if (p_sigma <= 0.0f) {
		if (curtain_volume) {
			curtain_volume->queue_free();
			curtain_volume = nullptr;
		}
		return;
	}
	if (!curtain_volume) {
		if (curtain_material.is_null()) {
			Ref<Shader> sh;
			sh.instantiate();
			sh->set_code(R"(shader_type fog;
global uniform sampler2D weather_rain_map;
global uniform vec4 weather_rain_rect;
uniform float density;
uniform float albedo;
uniform float rain_ref;
uniform vec3 drift;
uniform vec2 slant;
uniform float base;

float curtain_hash(ivec3 c) {
	uint h = (uint(c.x) * 73856093u) ^ (uint(c.y) * 19349663u) ^ (uint(c.z) * 83492791u);
	h ^= h >> 16u;
	h *= 0x7feb352du;
	h ^= h >> 15u;
	h *= 0x846ca68bu;
	h ^= h >> 16u;
	return float(h & 0xffffffu) / 16777216.0;
}
float curtain_noise(vec3 p) {
	vec3 i = floor(p);
	vec3 f = p - i;
	f = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
	ivec3 c = ivec3(i);
	float x00 = mix(curtain_hash(c), curtain_hash(c + ivec3(1, 0, 0)), f.x);
	float x10 = mix(curtain_hash(c + ivec3(0, 1, 0)), curtain_hash(c + ivec3(1, 1, 0)), f.x);
	float x01 = mix(curtain_hash(c + ivec3(0, 0, 1)), curtain_hash(c + ivec3(1, 0, 1)), f.x);
	float x11 = mix(curtain_hash(c + ivec3(0, 1, 1)), curtain_hash(c + ivec3(1, 1, 1)), f.x);
	return mix(mix(x00, x10, f.y), mix(x01, x11, f.y), f.z);
}

void fog() {
	vec3 p = WORLD_POSITION;
	// The column the drops at p land in: upwind by the slant times their height.
	vec2 q = p.xz + slant * (p.y - base);
	float cell = 1.0;
	if (rain_ref > 0.0 && weather_rain_rect.z > 0.0) {
		vec2 uv = clamp((q - weather_rain_rect.xy) / weather_rain_rect.zw, vec2(0.0), vec2(1.0));
		cell = clamp(textureLod(weather_rain_map, uv, 0.0).r / rain_ref, 0.0, 4.0);
	}
	// Curtains 4 to 6 m across in 16 m, three times as tall; a lognormal with sigma 1.3 over the noise's spread
	// (z's variance 0.79), scaled to mean 1.
	vec3 c = (vec3(q.x, p.y, q.y) - drift) / vec3(16.0, 53.0, 16.0);
	float n = curtain_noise(c) * 0.65 + curtain_noise(c * 2.7 + vec3(0.37, 0.11, 0.73)) * 0.35;
	float z = (n - 0.5) * 6.0;
	float l = exp(1.3 * z - 0.637);
	float e = pow(clamp(-2.0 * SDF / min(min(SIZE.x, SIZE.y), SIZE.z), 0.0, 1.0), 0.1);
	DENSITY = density * cell * l * e;
	ALBEDO = vec3(albedo);
}
)");
			curtain_material.instantiate();
			curtain_material->set_shader(sh);
		}
		curtain_volume = memnew(FogVolume);
		curtain_volume->set_shape(RSE::FOG_VOLUME_SHAPE_BOX);
		curtain_volume->set_material(curtain_material);
		curtain_volume->set_as_top_level(true);
		add_child(curtain_volume, false, INTERNAL_MODE_BACK);
	}
	// The pattern rides the wind and sinks slowly with the falling precipitation (the curtains' own drift, about an
	// eighth of the drops' fall); it leans downwind by the wind over the fall speed.
	const Vector2 wind = cur_wind_direction * cur_wind_speed;
	const float fall = MAX(p_fall, 0.3f);
	curtain_drift += Vector3(wind.x, -0.12f * fall, wind.y) * MAX(p_dt, 0.0f);
	curtain_material->set_shader_parameter("density", p_sigma);
	curtain_material->set_shader_parameter("albedo", p_albedo);
	curtain_material->set_shader_parameter("rain_ref", p_rain_ref);
	curtain_material->set_shader_parameter("drift", curtain_drift);
	curtain_material->set_shader_parameter("slant", wind / fall);
	curtain_material->set_shader_parameter("base", ground_height);
	const float width = MIN(extent, 2.0f * MAX(p_reach, 64.0f));
	curtain_volume->set_size(Vector3(width, 600.0f, width));
	curtain_volume->set_global_position(Vector3(p_at.x, ground_height + 250.0f, p_at.z));
}

void WeatherMap3D::set_rain_curtains(bool p_enabled) {
	if (rain_curtains == p_enabled) {
		return;
	}
	rain_curtains = p_enabled;
	applied_haze = -1.0f;
	if (is_inside_tree()) {
		_apply_haze();
	}
}

// Valley fog (docs/ideas/world-links.md, "Valley fog"): radiation fog fills a cold pool once its air cools to the dew
// point, from the floor up to where the pooled air is still saturated, and deepens over an hour or so; after sunrise
// or in a wind the pool mixes out and the fog lifts and goes (Whiteman 2000; Gultepe et al. 2007; Price 2011). Seen
// from the ridges it is a flat-topped sea filling the valleys.
// One row of the valley fog's level: for each cell, the saturated top of the lowest fogged floor within the cold
// pool's box (the first lowest in row order), as a depth over the cell's own ground.
struct ValleyFogLevelJob {
	const float *h = nullptr;
	const float *sat = nullptr;
	float *target = nullptr;
	int n = 0;
	int r = 1;

	void row(uint32_t p_z, void *) {
		const int z = int(p_z);
		for (int x = 0; x < n; x++) {
			const int i = z * n + x;
			const float g = h[i];
			float t = 0.0f;
			if (Math::is_finite(g)) {
				float low = Math::INF;
				float level = -Math::INF;
				for (int zz = MAX(z - r, 0); zz < MIN(z + r + 1, n); zz++) {
					for (int xx = MAX(x - r, 0); xx < MIN(x + r + 1, n); xx++) {
						const int j = zz * n + xx;
						if (sat[j] > -Math::INF && h[j] < low) {
							low = h[j];
							level = sat[j];
						}
					}
				}
				t = level > g ? level - g : 0.0f;
			}
			target[i] = t;
		}
	}
};

void WeatherMap3D::_update_valley_fog(float p_dt_h) {
	const int n = resolution;
	const bool ready = valley_fog && cold_pools && cell_height.size() == n * n && cell_pool.size() == n * n && cell_pool_depth.size() == n * n;
	if (!ready) {
		cell_valley_fog.clear();
		valley_fog_max = 0.0f;
		return;
	}
	if (cell_valley_fog.size() != n * n) {
		cell_valley_fog.resize(n * n);
		cell_valley_fog.fill(0.0f);
	}
	const float dew = get_air_dew_point();
	const float form = 1.0f - Math::exp(-MAX(p_dt_h, 0.0f) / 1.0f);
	const float lift = 1.0f - Math::exp(-MAX(p_dt_h, 0.0f) * (1.0f + cur_wind_speed / 3.0f) / 0.5f);
	float *f = cell_valley_fog.ptrw();
	const float *h = cell_height.ptr();
	const float *pl = cell_pool.ptr();
	const float *pd = cell_pool_depth.ptr();
	float deepest = 0.0f;
	Vector2 span(Math::INF, -Math::INF);
	if (valley_fog_image.is_null() || valley_fog_image->get_width() != n) {
		valley_fog_image = Image::create_empty(n, n, false, Image::FORMAT_RGH);
		valley_fog_texture.unref();
	}
	Vector<uint8_t> bytes;
	bytes.resize(n * n * 4);
	uint16_t *b = reinterpret_cast<uint16_t *>(bytes.ptrw());
	// The saturated layer from each cell's floor up: the pooled air at each height against the dew point there.
	LocalVector<float> sat;
	sat.resize(n * n);
	bool any_sat = false;
	for (int i = 0; i < n * n; i++) {
		const float g = h[i];
		float top = -Math::INF;
		if (Math::is_finite(g) && pl[i] > 0.05f) {
			const float depth = MAX(pd[i], 10.0f);
			for (int k = 0; k <= 12; k++) {
				const float dz = depth * float(k) / 12.0f;
				const float y = g + dz;
				const float t = cur_air_temperature - 0.0065f * (y - ground_height) - pl[i] * (1.0f - Math::smoothstep(0.0f, depth, dz));
				const float td = dew - 0.0018f * (y - ground_height);
				if (t > td) {
					break;
				}
				top = g + MAX(dz, 5.0f);
			}
		}
		sat[i] = top;
		any_sat = any_sat || top > -Math::INF;
	}
	// The fog fills the pool like water: one level across the basin, set by its lowest fogged floor (the pool's
	// deepest air is the coldest), so the top is flat and the slopes above it stay clear. With no saturated floor
	// anywhere (most days) every target is 0 and the search is skipped; otherwise it runs in parallel rows.
	LocalVector<float> targets;
	targets.resize(n * n);
	if (weather_reference_paths()) {
		ValleyFogLevelJob job{ h, sat.ptr(), targets.ptr(), n, MAX(1, int(Math::ceil(COLD_POOL_RADIUS / _cell_size()))) };
		for (int z = 0; z < n; z++) {
			job.row(uint32_t(z), nullptr);
		}
	} else if (any_sat) {
		ValleyFogLevelJob job{ h, sat.ptr(), targets.ptr(), n, MAX(1, int(Math::ceil(COLD_POOL_RADIUS / _cell_size()))) };
		const WorkerThreadPool::GroupID task = WorkerThreadPool::get_singleton()->add_template_group_task(&job, &ValleyFogLevelJob::row, (void *)nullptr, n, -1, true, String("WeatherMap3D valley fog"));
		WorkerThreadPool::get_singleton()->wait_for_group_task_completion(task);
	} else {
		memset(targets.ptr(), 0, sizeof(float) * n * n);
	}
	for (int i = 0; i < n * n; i++) {
		const float g = h[i];
		const float target = targets[i];
		f[i] += (target - f[i]) * (target > f[i] ? form : lift);
		if (f[i] < 0.2f && target <= 0.0f) {
			f[i] = 0.0f;
		}
		const float gy = Math::is_finite(g) ? g : ground_height;
		b[i * 2 + 0] = Math::make_half_float(gy + f[i]);
		b[i * 2 + 1] = Math::make_half_float(f[i]);
		if (f[i] > 1.0f) {
			deepest = MAX(deepest, f[i]);
			span.x = MIN(span.x, gy);
			span.y = MAX(span.y, gy + f[i]);
		}
	}
	valley_fog_max = deepest;
	valley_fog_span = span;
	// Most updates make the same map (no fog, the same floors): uploaded only when it changes (a dirty check).
	if (valley_fog_texture.is_valid() && valley_fog_bytes == bytes) {
		return;
	}
	valley_fog_bytes = bytes;
	valley_fog_image->set_data(n, n, false, Image::FORMAT_RGH, bytes);
	if (valley_fog_texture.is_null()) {
		valley_fog_texture = ImageTexture::create_from_image(valley_fog_image);
	} else {
		valley_fog_texture->update(valley_fog_image);
	}
}

void WeatherMap3D::_apply_valley_fog(bool p_active) {
	if (!p_active) {
		if (valley_fog_volume) {
			valley_fog_volume->queue_free();
			valley_fog_volume = nullptr;
		}
		return;
	}
	if (!valley_fog_volume) {
		if (valley_fog_material.is_null()) {
			Ref<Shader> sh;
			sh.instantiate();
			// The fog's top from the map (bilinear between cells, so it tapers to the ground at its edges), a few metres
			// soft; white droplets (single-scatter albedo near 1).
			sh->set_code(R"(shader_type fog;
uniform sampler2D fog_map : filter_linear, repeat_disable;
uniform vec4 map_rect;
uniform float density;
uniform float ms_gain = 1.0;
void fog() {
	vec2 uv = (WORLD_POSITION.xz - map_rect.xy) / map_rect.zw;
	vec2 e = min(uv, 1.0 - uv);
	vec2 t = texture(fog_map, uv).rg;
	float top = t.r;
	float d = density * smoothstep(0.5, 4.0, t.g) * (1.0 - smoothstep(top - 6.0, top + 1.0, WORLD_POSITION.y)) * smoothstep(0.0, 0.05, min(e.x, e.y));
	DENSITY = d;
	// Light scattered many times inside the fog (optical depths of several): the froxels light single scattering only,
	// so the further octaves (Wrenninge 2015) come in as a gain on the albedo over the froxel's own light (sun through
	// its shadows, sky, GI). A fixed emission here outshone a dawn scene several times over.
	ALBEDO = vec3(1.0 + ms_gain);
}
)");
			valley_fog_material.instantiate();
			valley_fog_material->set_shader(sh);
		}
		valley_fog_volume = memnew(FogVolume);
		valley_fog_volume->set_shape(RSE::FOG_VOLUME_SHAPE_BOX);
		valley_fog_volume->set_material(valley_fog_material);
		valley_fog_volume->set_as_top_level(true);
		add_child(valley_fog_volume, false, INTERNAL_MODE_BACK);
	}
	const Rect2 r = get_map_rect();
	valley_fog_material->set_shader_parameter("fog_map", valley_fog_texture);
	valley_fog_material->set_shader_parameter("map_rect", Vector4(r.position.x, r.position.y, r.size.x, r.size.y));
	valley_fog_material->set_shader_parameter("density", valley_fog_density);
	valley_fog_material->set_shader_parameter("ms_gain", valley_fog_multiple_scatter * VALLEY_FOG_MS_OCTAVES);
	const float lo = valley_fog_span.x - 5.0f;
	const float hi = valley_fog_span.y + 5.0f;
	valley_fog_volume->set_size(Vector3(r.size.x, MAX(hi - lo, 1.0f), r.size.y));
	valley_fog_volume->set_global_position(Vector3(r.position.x + 0.5f * r.size.x, 0.5f * (lo + hi), r.position.y + 0.5f * r.size.y));
}

void WeatherMap3D::set_valley_fog(bool p_enabled) {
	valley_fog = p_enabled;
	if (!valley_fog) {
		cell_valley_fog.clear();
		valley_fog_max = 0.0f;
	}
}

float WeatherMap3D::get_valley_fog_depth_at(Vector3 p_position) const {
	if (!valley_fog || cell_valley_fog.size() != resolution * resolution) {
		return 0.0f;
	}
	return MAX(_sample(cell_valley_fog, Vector2(p_position.x, p_position.z)), 0.0f);
}

float WeatherMap3D::get_valley_fog_top_at(Vector3 p_position) const {
	const float d = get_valley_fog_depth_at(p_position);
	if (d < 1.0f || cell_height.size() != resolution * resolution) {
		return -Math::INF;
	}
	const float g = _sample(cell_height, Vector2(p_position.x, p_position.z));
	return (Math::is_finite(g) ? g : ground_height) + d;
}

// Background aerosol haze. Koschmieder: a black target fades to the 2% contrast threshold at the
// meteorological visibility V, so the extinction is 3.912 / V. Hygroscopic aerosol swells with the
// relative humidity, its extinction growing as (1 - RH)^-gamma (Hanel 1976; Kasten 1969), gamma about
// 0.35 for continental aerosol, capped at RH 0.98 (beyond it the haze is mist, a different source).
// Its single-scatter albedo is about 0.9 (continental, mid-visible), and it thins with height over the
// boundary layer's scale height. The froxel fog lights it with the sun, the sun's shadow maps and the
// cloud shadow projected on the sun, which is where the shafts come from.
float WeatherMap3D::aerosol_extinction(float p_dry_visibility_km, float p_humidity) {
	const float rh = CLAMP(p_humidity, 0.0f, 0.98f);
	return 3.912f / (MAX(p_dry_visibility_km, 0.05f) * 1000.0f) * Math::pow(1.0f - rh, -0.35f);
}

float WeatherMap3D::get_aerosol_transmittance(Vector3 p_position, Vector3 p_to_sun) const {
	if (!aerosol_haze) {
		return 1.0f;
	}
	// Its extinction at the ground (the fires' smoke and the dust have their own, get_smoke_transmittance()), the
	// column above the point, and Chapman's air mass for a thin exponential layer (the sky shader's atmo_aerosol_tau).
	const float sigma = aerosol_extinction(haze_visibility, cur_air_humidity);
	const float h = MAX(haze_height, 10.0f);
	const float mu = MAX(p_to_sun.normalized().y, 0.0f);
	const float air_mass = 1.0f / Math::sqrt(mu * mu + 2.0f * h / (Math::PI * 6360e3f));
	return Math::exp(-sigma * h * Math::exp(-MAX(p_position.y, 0.0f) / h) * air_mass);
}

void WeatherMap3D::_update_aerosol() {
	if (!aerosol_haze) {
		if (applied_aerosol >= 0.0f) {
			// Marked cleared first: clearing re-applies the haze (_apply_haze), which comes back here.
			applied_aerosol = -1.0f;
			clear_precipitation_extinction(this);
		}
		return;
	}
	// Fires' smoke overhead adds its own (weather_smoke.cpp).
	const float sigma = aerosol_extinction(haze_visibility, cur_air_humidity) + _smoke_sigma();
	if (applied_aerosol < 0.0f || Math::abs(sigma - applied_aerosol) > 0.02f * applied_aerosol) {
		applied_aerosol = sigma;
		set_precipitation_extinction(this, sigma, haze_height, 0.9f);
	}
}

void WeatherMap3D::set_aerosol_haze(bool p_enabled) {
	aerosol_haze = p_enabled;
	if (is_inside_tree()) {
		_update_aerosol();
	}
}

void WeatherMap3D::set_haze_visibility(float p_km) {
	haze_visibility = MAX(p_km, 0.05f);
	applied_aerosol = aerosol_haze ? 0.0f : applied_aerosol;
}

void WeatherMap3D::set_haze_height(float p_m) {
	haze_height = MAX(p_m, 10.0f);
	applied_aerosol = aerosol_haze ? 0.0f : applied_aerosol;
	applied_sky_aerosol = Vector2(-1.0f, -1.0f);
}
