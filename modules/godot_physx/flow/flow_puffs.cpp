/**************************************************************************/
/*  flow_puffs.cpp                                                        */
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

#include "flow_puffs.h"

#include "physx_flow_3d.h"

#include "core/io/image.h"
#include "core/object/worker_thread_pool.h"
#include "core/os/os.h"
#include "scene/3d/multimesh_instance_3d.h"
#include "scene/resources/3d/primitive_meshes.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/shader.h"
#include "servers/physics_3d/physics_server_3d.h"
#include "servers/rendering/rendering_server.h"

#include "modules/world/world_contracts.h"

namespace {

// Entrainment: the speed air is drawn in at is ALPHA times the plume's speed along itself relative to the wind plus
// BETA times the wind across it (Devenish, Rooney, Webster and Thomson 2010, "The entrainment rate for buoyant plumes in
// a crossflow"; the values most plume models share, Costa et al. 2016, table of the eruptive column intercomparison).
constexpr float ALPHA = 0.1f;
constexpr float BETA = 0.5f;
// Once it drifts with the wind the air's own turbulence spreads it: Briggs' open-country plume in neutral air,
// about 0.07 m of spread a metre travelled.
constexpr float AMBIENT_SPREAD = 0.07f;
// Turbulent velocity of one puff against its neighbours, as a share of its speed relative to the air. Half of a plume's
// whole turbulence (about a quarter): the larger eddies move neighbours together, and a column torn by it breaks up.
constexpr float EDDY_SHARE = 0.12f;
// Flow's own burning constants (NvFlowAdvectionCombustionParams_default).
constexpr float BURN_PER_TEMP = 4.0f;
constexpr float FUEL_PER_BURN = 0.25f;
constexpr float TEMP_PER_BURN = 5.0f;
constexpr float SMOKE_PER_BURN = 3.0f;
constexpr float MIN_OPTICAL_DEPTH = 0.004f; // below it a puff is gone (one step of an 8 bit display)
constexpr float MAX_AGE = 180.0f;
constexpr float MAX_STRETCH = 4.0f; // a slice's length over its radius
constexpr uint64_t RAY_PERIOD = 4; // steps between a puff's looks ahead for walls
constexpr uint64_t SHADE_PERIOD = 4; // steps between its looks at the puffs shading it

// The sheets: TILES_X x TILES_Y lumps of noise-shaped smoke, lit from six sides.
constexpr int TILES_X = 4;
constexpr int TILES_Y = 2;
constexpr int TILE = 128;
constexpr int DEPTH = 32;
constexpr float SPRITE_SIGMA = 0.4f; // the Gaussian's sigma over the sprite's half size
constexpr float DEPTH_SCALE = 8.0f; // optical depth of an alpha of one

struct Shared {
	Ref<ImageTexture> sheet_a, sheet_b;
	Ref<Shader> shader;
	WorkerThreadPool::GroupID bake = WorkerThreadPool::INVALID_TASK_ID;
	Vector<uint8_t> pixels_a, pixels_b;
	uint8_t *write_a = nullptr, *write_b = nullptr;
	LocalVector<float> noise; // tiling value noise, NOISE cubed
};
Shared *shared = nullptr;

constexpr int NOISE = 32;

float noise_at(const float *p_noise, float x, float y, float z) {
	const int xi = (int)Math::floor(x), yi = (int)Math::floor(y), zi = (int)Math::floor(z);
	float fx = x - xi, fy = y - yi, fz = z - zi;
	fx = fx * fx * (3.0f - 2.0f * fx);
	fy = fy * fy * (3.0f - 2.0f * fy);
	fz = fz * fz * (3.0f - 2.0f * fz);
	auto at = [&](int i, int j, int k) {
		return p_noise[(((zi + k) & (NOISE - 1)) * NOISE + ((yi + j) & (NOISE - 1))) * NOISE + ((xi + i) & (NOISE - 1))];
	};
	const float a = Math::lerp(Math::lerp(at(0, 0, 0), at(1, 0, 0), fx), Math::lerp(at(0, 1, 0), at(1, 1, 0), fx), fy);
	const float b = Math::lerp(Math::lerp(at(0, 0, 1), at(1, 0, 1), fx), Math::lerp(at(0, 1, 1), at(1, 1, 1), fx), fy);
	return Math::lerp(a, b, fz);
}

// Light left after p_depth of smoke. Two octaves of the multiple scattering approximation of Wrenninge et al. 2013, as
// in Hillaire 2016: the light scattered more than once goes deeper than the first.
float light_left(float p_depth) {
	return (Math::exp(-p_depth) + 0.5f * Math::exp(-0.25f * p_depth)) / 1.5f;
}

// One lump: a Gaussian ball broken up by noise, and for each of its pixels the light that reaches the smoke seen there from
// each of six sides -- what a simulation package bakes into a six-way sheet (docs/ideas/smoke-shadows-six-way.md).
void bake_tile(void *, uint32_t p_tile) {
	constexpr float BAKE_DEPTH = 3.0f; // optical depth through the middle while it is lit
	LocalVector<float> d;
	d.resize(TILE * TILE * DEPTH);
	const float *noise = shared->noise.ptr();
	RandomPCG rng(p_tile * 7919 + 17);
	Vector3 offset; // a draw a line: the order arguments are worked out in is the compiler's
	for (int a = 0; a < 3; a++) {
		offset[a] = rng.randf() * NOISE;
	}
	const float dz = 2.0f / DEPTH;
	const float dx = 2.0f / TILE;
	double sum = 0.0;
	for (int k = 0; k < DEPTH; k++) {
		const float z = (k + 0.5f) * dz - 1.0f;
		for (int j = 0; j < TILE; j++) {
			const float y = 1.0f - (j + 0.5f) * dx;
			for (int i = 0; i < TILE; i++) {
				const float x = (i + 0.5f) * dx - 1.0f;
				const float r2 = x * x + y * y + z * z;
				float v = 0.0f;
				if (r2 < 1.0f) {
					float n = 0.0f, amplitude = 0.5f, f = 2.3f;
					for (int o = 0; o < 4; o++) {
						n += amplitude * Math::abs(2.0f * noise_at(noise, x * f + offset.x, y * f + offset.y, z * f + offset.z) - 1.0f);
						amplitude *= 0.5f;
						f *= 2.03f;
					}
					// Billows (Perlin's turbulence, inverted) eat into the ball from its edge.
					// An uneven ball: its radius swells and sinks with slow noise, or a row of them reads as beads.
					const float swell = noise_at(noise, x * 1.6f + offset.y, y * 1.6f + offset.z, z * 1.6f + offset.x) - 0.5f;
					const float r = MAX(Math::sqrt(r2) + 0.75f * swell, 0.0f);
					const float ball = Math::exp(-0.5f * r * r / (SPRITE_SIGMA * SPRITE_SIGMA));
					v = MAX(ball * 1.35f - 1.1f * n * (0.35f + 0.65f * Math::sqrt(r2)), 0.0f);
					// A thin smooth halo round it, or very thick smoke would end in the noise's torn edge.
					v = 0.8f * v + 0.2f * Math::exp(-0.5f * r2 / (SPRITE_SIGMA * SPRITE_SIGMA));
					v *= CLAMP((1.0f - r2) * 3.0f, 0.0f, 1.0f);
				}
				d[(k * TILE + j) * TILE + i] = v;
				sum += v;
			}
		}
	}
	// Its optical depth over the sprite adds up to the smooth Gaussian's with one at the centre, so the noise neither
	// makes nor loses smoke.
	const float mean = (float)(sum * dz * dx * dx);
	const float to_depth = float(2.0 * Math::PI) * SPRITE_SIGMA * SPRITE_SIGMA / MAX(mean, 1e-6f);
	LocalVector<float> lit[6]; // right, top, back, left, bottom, front
	for (LocalVector<float> &l : lit) {
		l.resize(d.size());
	}
	auto index = [](int i, int j, int k) { return (k * TILE + j) * TILE + i; };
	const float scale = BAKE_DEPTH * to_depth;
	auto run = [&](LocalVector<float> &r_lit, int p_count, float p_step, auto p_at) {
		float depth = 0.0f;
		for (int s = 0; s < p_count; s++) {
			const int c = p_at(s);
			const float here = d[c] * scale * p_step;
			r_lit[c] = light_left(depth + 0.5f * here);
			depth += here;
		}
	};
	for (int k = 0; k < DEPTH; k++) {
		for (int j = 0; j < TILE; j++) {
			run(lit[0], TILE, dx, [&](int s) { return index(TILE - 1 - s, j, k); });
			run(lit[3], TILE, dx, [&](int s) { return index(s, j, k); });
		}
		for (int i = 0; i < TILE; i++) {
			run(lit[1], TILE, dx, [&](int s) { return index(i, s, k); });
			run(lit[4], TILE, dx, [&](int s) { return index(i, TILE - 1 - s, k); });
		}
	}
	const int tx = (int)p_tile % TILES_X, ty = (int)p_tile / TILES_X;
	for (int j = 0; j < TILE; j++) {
		for (int i = 0; i < TILE; i++) {
			// z grows toward the camera.
			run(lit[5], DEPTH, dz, [&](int s) { return index(i, j, DEPTH - 1 - s); });
			run(lit[2], DEPTH, dz, [&](int s) { return index(i, j, s); });
			float seen = 1.0f, weight = 0.0f, light[6] = {}, column = 0.0f;
			for (int k = DEPTH - 1; k >= 0; k--) {
				const int c = index(i, j, k);
				const float t = Math::exp(-d[c] * scale * dz);
				// A trace of weight everywhere, or a clear pixel's light would be nought over nought, and filtering
				// would draw it as a dark rim.
				const float w = seen * (1.0f - t) + 1e-5f;
				for (int m = 0; m < 6; m++) {
					light[m] += w * lit[m][c];
				}
				weight += w;
				seen *= t;
				column += d[c] * to_depth * dz;
			}
			const int p = ((ty * TILE + j) * TILES_X * TILE + tx * TILE + i) * 4;
			for (int m = 0; m < 3; m++) {
				shared->write_a[p + m] = (uint8_t)CLAMP(light[m] / weight * 255.0f + 0.5f, 0.0f, 255.0f);
				shared->write_b[p + m] = (uint8_t)CLAMP(light[m + 3] / weight * 255.0f + 0.5f, 0.0f, 255.0f);
			}
			shared->write_a[p + 3] = (uint8_t)CLAMP(column * 0.25f * 255.0f + 0.5f, 0.0f, 255.0f);
			shared->write_b[p + 3] = 255;
		}
	}
}

const char *SHADER = R"(shader_type spatial;
render_mode blend_premul_alpha, depth_draw_never, cull_disabled, specular_disabled, shadows_disabled;

// PhysXFlow3D's puffs (docs/ideas/flow-stand-in-smoke.md).
// A: light from right, top and back, optical depth / 4. B: light from left, bottom and front.
uniform sampler2D sheet_a : filter_linear_mipmap, repeat_disable;
uniform sampler2D sheet_b : filter_linear_mipmap, repeat_disable;
uniform vec4 smoke_ramp[8];
uniform vec4 glow_ramp[8];
uniform vec4 thick_ramp[8];
uniform float depth_scale;

varying flat vec4 puff; // optical depth, temperature over the ramp, 1 / fade height, the ground's height
varying flat vec3 toward; // light the other puffs leave this one from right, top, back
varying flat vec3 away; // and from left, bottom, front
varying float height; // both heights from the puff's middle

void vertex() {
	// In view space, which keeps its precision far from the origin.
	vec3 centre = (MODELVIEW_MATRIX * vec4(0.0, 0.0, 0.0, 1.0)).xyz;
	float size = length(MODELVIEW_MATRIX[0].xyz);
	float far = length(centre);
	// Faces the eye itself, not the screen, so a wide puff at the edge of the view isn't seen aslant.
	vec3 n = -centre / max(far, 1e-4);
	vec3 up = VIEW_MATRIX[1].xyz;
	vec3 x = cross(up, n);
	x = dot(x, x) > 1e-4 ? normalize(x) : vec3(1.0, 0.0, 0.0);
	vec3 y = cross(n, x);
	float c = cos(COLOR.r);
	float s = sin(COLOR.r);
	// The slice's length along its way, as far as it shows from here; seen from its end it is as thick as it is long.
	vec3 way = MODELVIEW_MATRIX[1].xyz / max(size, 1e-4);
	way -= n * dot(way, n);
	float stretch = max(length(way), 1.0);
	way = normalize(way + vec3(1e-5, 0.0, 0.0));
	MODELVIEW_MATRIX = mat4(vec4((x * c + y * s) * size, 0.0), vec4((y * c - x * s) * size, 0.0), vec4(n * size, 0.0), vec4(centre, 1.0));
	MODELVIEW_NORMAL_MATRIX = mat3(MODELVIEW_MATRIX);
	vec3 corner = mat3(MODELVIEW_MATRIX) * VERTEX;
	corner += way * dot(corner, way) * (stretch - 1.0);
	VERTEX = transpose(mat3(MODELVIEW_MATRIX)) * corner / max(size * size, 1e-8);
	height = dot(up, corner);
	// A puff the eye is in thins out instead of filling the view with one flat card.
	float near = smoothstep(0.2, 1.0, far / max(size, 1e-4));
	puff = vec4(COLOR.a * depth_scale * near / stretch, COLOR.b, 1.0 / max(0.35 * size, 0.05), INSTANCE_CUSTOM.w);
	vec3 packed_light = floor(INSTANCE_CUSTOM.xyz + 0.5);
	toward = floor((packed_light + 0.5) / 45.0);
	away = (packed_light - toward * 45.0) / 44.0;
	toward /= 44.0;
	float tile = floor(COLOR.g + 0.5);
	UV = (UV + vec2(mod(tile, 4.0), floor(tile * 0.25 + 0.01))) * vec2(0.25, 0.5);
}

void fragment() {
	vec4 a = texture(sheet_a, UV);
	// It thins into the ground instead of being cut by it: no copy of the depth buffer, which a phone pays for.
	float depth = puff.x * a.a * 4.0 * clamp((height - puff.w) * puff.z, 0.0, 1.0);
	float alpha = 1.0 - exp(-depth);
	if (alpha < 0.002) {
		discard;
	}
	vec4 b = texture(sheet_b, UV);
	// Hottest in its thick middle: cold air has mixed into the rim, so a flame ends in thin tongues.
	float t = min(min(puff.y, 1.2) * mix(0.35, 1.0, smoothstep(0.0, 0.45, a.a)), 1.0) * 7.0;
	int i = min(int(t), 6);
	vec4 glow = mix(glow_ramp[i], glow_ramp[i + 1], t - float(i));
	// Thin smoke gives back light scattered once, thick smoke light scattered many times: its colour deepens.
	vec3 smoke = mix(mix(smoke_ramp[i], smoke_ramp[i + 1], t - float(i)).rgb, mix(thick_ramp[i], thick_ramp[i + 1], t - float(i)).rgb, alpha);
	SIX_WAY_RTB = a.rgb * toward;
	SIX_WAY_LBF = b.rgb * away;
	ALBEDO = smoke * (1.0 - glow.a);
	EMISSION = glow.rgb;
	SPECULAR = 0.0; // no sky mirrored in it
	ALPHA = alpha;
	PREMUL_ALPHA_FACTOR = alpha; // after the fog, which would otherwise be added whole over every card
}
)";

// Makes the shader and starts the bake; true once the sheets are there.
bool shared_ready() {
	if (shared == nullptr) {
		shared = memnew(Shared);
		shared->shader.instantiate();
		shared->shader->set_code(SHADER);
		RandomPCG rng(5);
		shared->noise.resize(NOISE * NOISE * NOISE);
		for (float &v : shared->noise) {
			v = rng.randf();
		}
		const int bytes = TILES_X * TILES_Y * TILE * TILE * 4;
		shared->pixels_a.resize(bytes);
		shared->pixels_b.resize(bytes);
		shared->write_a = shared->pixels_a.ptrw();
		shared->write_b = shared->pixels_b.ptrw();
		shared->bake = WorkerThreadPool::get_singleton()->add_native_group_task(&bake_tile, nullptr, TILES_X * TILES_Y, -1, false, SNAME("FlowPuffsBake"));
	}
	if (shared->bake != WorkerThreadPool::INVALID_TASK_ID) {
		if (!WorkerThreadPool::get_singleton()->is_group_task_completed(shared->bake)) {
			return false;
		}
		WorkerThreadPool::get_singleton()->wait_for_group_task_completion(shared->bake);
		shared->bake = WorkerThreadPool::INVALID_TASK_ID;
		auto to_texture = [](Vector<uint8_t> &r_pixels) {
			Ref<Image> image = Image::create_from_data(TILES_X * TILE, TILES_Y * TILE, false, Image::FORMAT_RGBA8, r_pixels);
			image->generate_mipmaps();
			r_pixels.clear();
			return ImageTexture::create_from_image(image);
		};
		shared->sheet_a = to_texture(shared->pixels_a);
		shared->sheet_b = to_texture(shared->pixels_b);
		shared->noise.reset();
	}
	return true;
}

// How much light a deep cloud gives back when each scatter keeps p_albedo of it (van de Hulst's fit for a half space,
// by the similarity parameter): 0.95 a scatter is 0.37 of the light, 0.75 is 0.12, which is why thick dust is so much
// browner than a thin veil of it.
float thick_albedo(float p_albedo, float p_anisotropy) {
	const float w = CLAMP(p_albedo, 0.0f, 0.9999f);
	const float s = Math::sqrt((1.0f - w) / (1.0f - w * CLAMP(p_anisotropy, 0.0f, 0.95f)));
	return (1.0f - s) * (1.0f - 0.139f * s) / (1.0f + 1.17f * s);
}

Transform3D emitter_transform(const FlowBackend::Emitter &p_emitter) {
	Transform3D t;
	for (int c = 0; c < 3; c++) {
		t.basis.set_column(c, Vector3(p_emitter.basis[c][0], p_emitter.basis[c][1], p_emitter.basis[c][2]));
	}
	t.origin = Vector3(p_emitter.origin[0], p_emitter.origin[1], p_emitter.origin[2]);
	return t;
}

Vector3 emitter_velocity(const FlowBackend::Emitter &p_emitter, const Transform3D &p_transform) {
	return p_transform.basis.xform(Vector3(p_emitter.velocity[0], p_emitter.velocity[1], p_emitter.velocity[2]));
}

Vector3 emitter_half_size(const FlowBackend::Emitter &p_emitter) {
	return p_emitter.shape == FlowBackend::Emitter::SHAPE_BOX ? Vector3(p_emitter.half_size[0], p_emitter.half_size[1], p_emitter.half_size[2]) : Vector3(p_emitter.radius, p_emitter.radius, p_emitter.radius);
}

float gauss(RandomPCG &r_rng) {
	return (float)r_rng.randfn(0.0, 1.0);
}

} // namespace

void FlowPuffs::free_shared() {
	if (shared != nullptr) {
		if (shared->bake != WorkerThreadPool::INVALID_TASK_ID) {
			WorkerThreadPool::get_singleton()->wait_for_group_task_completion(shared->bake);
		}
		memdelete(shared);
		shared = nullptr;
	}
}

FlowPuffs::~FlowPuffs() {
	// The instance is the flow's child, and goes with it.
}

void FlowPuffs::clear() {
	puffs.clear();
	sources.clear();
	stats = Stats();
	if (multimesh.is_valid()) {
		multimesh->set_visible_instance_count(0);
	}
}

void FlowPuffs::_update_radius(Puff &r_puff) const {
	const float length = MAX(r_puff.velocity.length(), r_puff.min_speed) * r_puff.interval;
	r_puff.radius = Math::sqrt(r_puff.volume / (float(Math::PI) * MAX(length, 1e-3f)));
	// A slice much longer than it is wide has come away from its neighbours: no thinner than this.
	r_puff.radius = MAX(r_puff.radius, Math::pow(r_puff.volume / (float(Math::PI) * MAX_STRETCH), 1.0f / 3.0f));
	r_puff.stretch = CLAMP(length / r_puff.radius, 1.0f, MAX_STRETCH);
}

// Burning, cooling and lift: Flow's own rules (AdvectionCommon.hlsli with patch 0017). Hot gas cools and rises whether
// or not it burns.
void FlowPuffs::_burn(Puff &r_puff, const FlowBackend::Settings &p_settings, float p_delta) const {
	const Vector3 gravity(p_settings.gravity[0], p_settings.gravity[1], p_settings.gravity[2]);
	if (p_settings.combustion) {
		if (r_puff.temperature > p_settings.ignition_temperature && r_puff.fuel > 0.0f) {
			const float burn = MIN(BURN_PER_TEMP * (CLAMP(r_puff.temperature, 0.0f, 1.0f) - p_settings.ignition_temperature) * p_delta, r_puff.fuel / FUEL_PER_BURN);
			r_puff.fuel -= FUEL_PER_BURN * burn;
			r_puff.temperature += TEMP_PER_BURN * burn;
			r_puff.smoke += SMOKE_PER_BURN * burn;
		}
	}
	r_puff.temperature = CLAMP(r_puff.temperature * (float)Math::exp(-p_settings.cooling_rate * p_delta), -1.0f, 1.0f);
	r_puff.velocity -= gravity * (p_settings.buoyancy * r_puff.temperature * p_delta);
	r_puff.velocity -= gravity * (p_settings.smoke_buoyancy * CLAMP(r_puff.smoke, 0.0f, 1.0f) * p_delta);
}

void FlowPuffs::_emit(const FlowBackend::Emitter &p_emitter, Source &r_source, const FlowBackend::Settings &p_settings, const Vector3 &p_wind, float p_delta, uint32_t p_max) {
	r_source.time += p_delta;
	if (p_emitter.collision || (p_emitter.smoke <= 0.0f && p_emitter.fuel <= 0.0f && p_emitter.burn <= 0.0f)) {
		return;
	}
	const Transform3D xf = emitter_transform(p_emitter);
	const bool box = p_emitter.shape == FlowBackend::Emitter::SHAPE_BOX;
	const Vector3 scale = xf.basis.get_scale_abs();
	const Vector3 half = emitter_half_size(p_emitter) * scale;
	const float volume = box ? 8.0f * half.x * half.y * half.z : float(4.0 / 3.0 * Math::PI) * half.x * half.y * half.z;
	const float c = MAX(p_emitter.couple_rate, 0.0f);
	if (volume <= 0.0f || c <= 0.0f) {
		return;
	}
	// What leaves the source: gas followed through it, taking on the emitter's values at the couple rate, burning and
	// rising on the way as it does afterwards.
	const Vector3 target = emitter_velocity(p_emitter, xf);
	const float across = Math::pow((float)volume, 1.0f / 3.0f);
	constexpr int SLICES = 24;
	constexpr float SLOWEST = 0.2f; // m/s
	Vector3 v = p_wind;
	Puff gas;
	float inside = 0.0f; // seconds
	for (int i = 0; i < SLICES && inside < 3.0f; i++) {
		const float t = across / SLICES / MAX((float)v.length(), SLOWEST);
		const float share = 1.0f - Math::exp(-c * t);
		v += (target - v) * share;
		gas.smoke += (MAX(p_emitter.smoke, gas.smoke) - gas.smoke) * share;
		gas.fuel += (p_emitter.fuel - gas.fuel) * (p_emitter.fuel > 0.0f ? share : 0.0f);
		gas.temperature += (p_emitter.temperature - gas.temperature) * share;
		gas.velocity = v;
		_burn(gas, p_settings, t);
		v = gas.velocity;
		inside += t;
	}
	const float speed = MAX((float)v.length(), SLOWEST);
	// It speeds up on the way and draws together, taking air in from the sides: what leaves is between what came through
	// at the mean speed and what the whole source would give at the last.
	const float mean_speed = 0.5f * (across / MAX(inside, 1e-3f) + speed);
	const Vector3 dir = v.length_squared() > 1e-6f ? v.normalized() : Vector3(0, 1, 0);
	const Vector3 local = xf.basis.orthonormalized().xform_inv(dir).abs();
	const float area = box ? 4.0f * (local.x * half.y * half.z + local.y * half.x * half.z + local.z * half.x * half.y) : float(Math::PI) * Math::pow((float)(half.x * half.y * half.z), 2.0f / 3.0f);
	// A wide source (a wall of dust) is several plumes side by side.
	const float round = Math::sqrt(area * MIN(mean_speed / speed, 1.0f) / float(Math::PI));
	const float narrow = MAX(MIN(half.x, MIN(half.y, half.z)), 0.25f * round);
	const int streams = CLAMP((int)Math::round(round * round / (narrow * narrow)), 1, 8);
	const float radius = round / Math::sqrt((float)streams);
	// Close enough to overlap; further apart as the budget fills.
	const float used = (float)puffs.size() / (float)MAX(p_max, 1u);
	const float interval = 0.3f * radius / speed * (1.0f + 6.0f * MAX(used - 0.4f, 0.0f)) / streams;
	const float flux = area * MIN(mean_speed, speed) + MAX(p_emitter.divergence, 0.0f) * volume * (1.0f - Math::exp(-c * inside));
	r_source.time = MIN(r_source.time, 1.0f);
	int most = 16;
	while (r_source.time >= interval && most-- > 0) {
		if (puffs.size() >= p_max) {
			// Full: the smoke waits for a place, and the next puff holds more of it.
			return;
		}
		const float held_time = most == 0 ? r_source.time : interval;
		r_source.time -= held_time;
		Puff p;
		const Vector3 spread = box ? half * MAX(1.0f - radius / MAX(round, 1e-3f), 0.35f) : half * 0.35f;
		Vector3 offset;
		for (int a = 0; a < 3; a++) {
			offset[a] = (2.0f * rng.randf() - 1.0f) * spread[a];
		}
		p.position = xf.origin + xf.basis.orthonormalized().xform(offset) + dir * (speed * r_source.time);
		p.velocity = v;
		p.interval = held_time * streams;
		p.min_speed = 0.25f * speed;
		p.volume = MAX(flux * held_time, 1e-6f);
		p.smoke = gas.smoke;
		p.temperature = gas.temperature;
		p.fuel = gas.fuel;
		p.angle = rng.randf() * float(Math::TAU);
		p.spin = (rng.randf() - 0.5f) * 0.5f;
		p.variant = rng.rand() % (TILES_X * TILES_Y);
		p.phase = rng.rand();
		_update_radius(p);
		puffs.push_back(p);
	}
}

void FlowPuffs::step(PhysXFlow3D *p_owner, const LocalVector<FlowBackend::Emitter> &p_emitters, const LocalVector<ObjectID> &p_ids, const FlowBackend::Settings &p_settings, PhysicsDirectSpaceState3D *p_space, uint32_t p_mask, float p_extinction, float p_delta, uint32_t p_max) {
	const uint64_t start = OS::get_singleton()->get_ticks_usec();
	steps++;
	const float dt = MIN(p_delta, 0.1f);
	const WorldWeather *weather = p_owner->is_weather_wind() ? WorldContracts::weather() : nullptr;
	if (weather != nullptr && !weather->has_provider()) {
		weather = nullptr;
	}
	for (uint32_t i = 0; i < p_emitters.size(); i++) {
		Source &s = sources[p_ids[i]];
		if (s.seen + 1 != steps) {
			s.time = 0.0f; // it was off
		}
		s.seen = steps;
		const FlowBackend::Emitter &e = p_emitters[i];
		const Vector3 at(e.origin[0], e.origin[1], e.origin[2]);
		_emit(e, s, p_settings, weather ? weather->wind_at(at) : Vector3(), dt, p_max);
	}
	if (steps % 256 == 0) {
		LocalVector<ObjectID> gone;
		for (const KeyValue<ObjectID, Source> &kv : sources) {
			if (kv.value.seen != steps) {
				gone.push_back(kv.key);
			}
		}
		for (const ObjectID &id : gone) {
			sources.erase(id);
		}
	}

	const float smoke_damping = 1.0f - Math::pow(1.0f - CLAMP(p_settings.smoke_damping, 0.0f, 0.9999f), dt);
	stats = Stats();
	for (uint32_t i = 0; i < puffs.size();) {
		Puff &p = puffs[i];
		p.age += dt;
		// Emitters push the gas inside them, their own or another's (a vortex's core, a fan).
		for (const FlowBackend::Emitter &e : p_emitters) {
			const Transform3D xf = emitter_transform(e);
			const Vector3 half = emitter_half_size(e);
			if (e.collision || p.position.distance_squared_to(xf.origin) > half.length_squared() * xf.basis.get_scale_abs().length_squared()) {
				continue;
			}
			const Vector3 local = xf.affine_inverse().xform(p.position);
			const bool inside = e.shape == FlowBackend::Emitter::SHAPE_BOX ? (Math::abs(local.x) < half.x && Math::abs(local.y) < half.y && Math::abs(local.z) < half.z) : local.length_squared() < half.x * half.x;
			if (inside) {
				p.velocity = p.velocity.lerp(emitter_velocity(e, xf), 1.0f - Math::exp(-e.couple_rate * dt));
			}
		}
		_burn(p, p_settings, dt);
		// Air mixed in.
		const Vector3 wind = weather ? weather->wind_at(p.position) : Vector3();
		const Vector3 relative = p.velocity - wind;
		const float speed = p.velocity.length();
		const Vector3 along = speed > 1e-3f ? p.velocity / speed : Vector3(0, 1, 0);
		const float slip = Math::abs(relative.dot(along));
		const float side = (relative - along * relative.dot(along)).length();
		const float drawn_in = ALPHA * slip + BETA * side + AMBIENT_SPREAD * wind.length();
		const float growth = 2.0f * drawn_in / MAX(p.radius, 0.02f) * dt;
		const float kept = Math::exp(-growth);
		p.volume /= kept;
		p.smoke *= kept;
		p.temperature *= kept;
		p.fuel *= kept;
		p.velocity = wind + relative * kept;
		// Turbulence: an Ornstein-Uhlenbeck velocity, as Lagrangian dispersion models carry their particles (Thomson
		// 1987), whose eddies are the plume's own size.
		const float sigma = EDDY_SHARE * relative.length() + AMBIENT_SPREAD * wind.length();
		const float memory = Math::exp(-dt * MAX(sigma, 0.02f) / MAX(p.radius, 0.05f));
		const float kick = sigma * Math::sqrt(MAX(1.0f - memory * memory, 0.0f));
		for (int a = 0; a < 3; a++) {
			p.eddy[a] = p.eddy[a] * memory + gauss(rng) * kick;
		}
		// Flow's loss of smoke: the larger of a share a second and an amount a second.
		p.smoke -= MIN(p.smoke, MAX(p.smoke * smoke_damping, p_settings.smoke_fade * dt));
		// Ground and walls. A ray every few steps along the way ahead; the ground's height is kept between.
		if ((steps + p.phase) % RAY_PERIOD == 0 || p.age <= dt) {
			p.floor = p_owner->puff_floor(p.position);
			const Vector3 ahead = (p.velocity + p.eddy) * (dt * RAY_PERIOD) + p.velocity.normalized() * (0.5f * p.radius);
			if (p_space != nullptr && ahead.length_squared() > 1e-6f) {
				PhysicsDirectSpaceState3D::RayParameters ray;
				ray.from = p.position;
				ray.to = p.position + ahead;
				ray.collision_mask = p_mask;
				PhysicsDirectSpaceState3D::RayResult hit;
				if (p_space->intersect_ray(ray, hit)) {
					p.velocity = p.velocity.slide(hit.normal);
					p.eddy = p.eddy.slide(hit.normal);
				}
			}
		}
		p.position += (p.velocity + p.eddy) * dt;
		_update_radius(p);
		const float lowest = p.floor + 0.5f * p.radius;
		if (p.position.y < lowest) {
			p.position.y += (lowest - (float)p.position.y) * (1.0f - Math::exp(-4.0f * dt));
			p.position.y = MAX((float)p.position.y, p.floor + 0.05f);
			p.velocity.y = MAX(p.velocity.y, 0.0f);
			p.eddy.y = MAX(p.eddy.y, 0.0f);
		}
		p.angle = Math::fposmod(p.angle + p.spin * dt, float(Math::TAU));
		const float mass = p.smoke * p.volume;
		const float sigma_draw = 0.5f * p.radius;
		const float depth = p_extinction * mass / (float(Math::TAU) * sigma_draw * sigma_draw);
		p.depth = depth;
		// Clear gas still counts while it burns: it is about to make smoke.
		const bool burning = p_settings.combustion && p.fuel > 1e-4f && p.temperature > p_settings.ignition_temperature;
		if ((depth < MIN_OPTICAL_DEPTH && !burning) || p.age > MAX_AGE || !p.position.is_finite()) {
			puffs.remove_at_unordered(i);
			continue;
		}
		const AABB box(p.position - Vector3(p.radius, p.radius, p.radius), Vector3(2, 2, 2) * p.radius);
		stats.bounds = stats.puffs == 0 ? box : stats.bounds.merge(box);
		stats.puffs++;
		stats.smoke += mass;
		i++;
	}
	_shade();
	stats.step_ms = (OS::get_singleton()->get_ticks_usec() - start) / 1000.0;
}

// The light the other puffs leave each one, from six sides: the smoke between it and a light far away along each axis,
// every puff a Gaussian ball. The six-way sheet lights a puff by itself; this is the plume round it, so its core and
// the side away from the light go dark (Unity's six-way material leaves that to the scene's shadows, which no phone draws
// from smoke). A quarter of the puffs a step.
void FlowPuffs::_shade() {
	const uint32_t count = puffs.size();
	for (uint32_t i = 0; i < count; i++) {
		Puff &p = puffs[i];
		const bool fresh = p.age < 0.05f;
		if ((steps + p.phase) % SHADE_PERIOD != 0 && !fresh) {
			continue;
		}
		float depth[6] = {};
		for (uint32_t j = 0; j < count; j++) {
			const Puff &q = puffs[j];
			const float d[3] = { (float)(q.position.x - p.position.x), (float)(q.position.y - p.position.y), (float)(q.position.z - p.position.z) };
			const float d2 = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
			const float sigma2 = 0.25f * q.radius * q.radius;
			for (int a = 0; a < 3; a++) {
				const float off = d2 - d[a] * d[a]; // squared distance from the axis through this puff
				if (i == j || off > 9.0f * sigma2) {
					continue;
				}
				// How much of the other lies on each side of this one's middle: a smooth step over its size.
				const float side = CLAMP(0.5f + 0.5f * d[a] / q.radius, 0.0f, 1.0f);
				const float t = q.depth / q.stretch * Math::exp(-0.5f * off / sigma2);
				depth[a] += t * side;
				depth[a + 3] += t * (1.0f - side);
			}
		}
		for (int a = 0; a < 6; a++) {
			const float now = Math::exp(-depth[a]);
			p.lit[a] = fresh ? now : 0.5f * (p.lit[a] + now);
		}
	}
}

void FlowPuffs::_create(PhysXFlow3D *p_owner) {
	Ref<QuadMesh> quad;
	quad.instantiate();
	quad->set_size(Vector2(2, 2));
	material.instantiate();
	material->set_shader(shared->shader);
	material->set_shader_parameter("sheet_a", shared->sheet_a);
	material->set_shader_parameter("sheet_b", shared->sheet_b);
	material->set_shader_parameter("depth_scale", DEPTH_SCALE);
	quad->set_material(material);
	multimesh.instantiate();
	multimesh->set_transform_format(MultiMesh::TRANSFORM_3D);
	multimesh->set_use_colors(true);
	multimesh->set_use_custom_data(true);
	multimesh->set_mesh(quad);
	instance = memnew(MultiMeshInstance3D);
	instance->set_name("Puffs");
	instance->set_multimesh(multimesh);
	instance->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	p_owner->add_child(instance, false, Node::INTERNAL_MODE_BACK);
	instance->set_as_top_level(true);
	// The rows are written every frame in a new order: blending them with the last tick's would mix up the puffs.
	instance->set_physics_interpolation_mode(Node::PHYSICS_INTERPOLATION_MODE_OFF);
}

void FlowPuffs::draw(PhysXFlow3D *p_owner, const Look &p_look, const Vector3 &p_eye) {
	if (puffs.is_empty()) {
		if (instance != nullptr) {
			instance->hide();
		}
		return;
	}
	if (!shared_ready()) {
		return;
	}
	if (instance == nullptr) {
		_create(p_owner);
	}
	instance->show();
	PackedVector4Array smoke, thick, glow;
	// Scattered once, 1 / (4 pi) goes to every side where the card's surface returns 1 / pi. Twice both, which
	// measured closest to Flow's smoke in docs/bench/flow_puffs.
	const float thin_share = 2.0f * 0.25f * p_look.strength;
	const float thick_share = 2.0f * p_look.strength;
	for (int i = 0; i < Look::RAMP_POINTS; i++) {
		const Color &s = p_look.smoke[i];
		const Color &g = p_look.glow[i];
		smoke.push_back(Vector4(s.r, s.g, s.b, 1.0f) * thin_share);
		thick.push_back(Vector4(thick_albedo(s.r, p_look.anisotropy), thick_albedo(s.g, p_look.anisotropy), thick_albedo(s.b, p_look.anisotropy), 1.0f) * thick_share);
		glow.push_back(Vector4(g.r, g.g, g.b, g.a));
	}
	material->set_shader_parameter("smoke_ramp", smoke);
	material->set_shader_parameter("thick_ramp", thick);
	material->set_shader_parameter("glow_ramp", glow);
	const uint32_t count = puffs.size();
	if ((uint32_t)multimesh->get_instance_count() < count) {
		multimesh->set_instance_count(Math::next_power_of_2(MAX(count, 32u)));
	}
	order.resize(count);
	for (uint32_t i = 0; i < count; i++) {
		order[i] = Pair<float, uint32_t>(-(float)puffs[i].position.distance_squared_to(p_eye), i);
	}
	order.sort();
	// Relative to their middle: the buffer is in single precision whatever the engine's positions are.
	const Vector3 origin = stats.bounds.get_center().round();
	instance->set_global_transform(Transform3D(Basis(), origin));
	constexpr int STRIDE = 12 + 4 + 4;
	buffer.resize_initialized(multimesh->get_instance_count() * STRIDE);
	float *w = buffer.ptrw();
	// The splat that casts the smoke shadow spreads its peak over a Gaussian of half the card's half size; the card's own
	// is SPRITE_SIGMA of it. The same smoke, so less at the peak.
	const float shadow = (SPRITE_SIGMA / 0.5f) * (SPRITE_SIGMA / 0.5f);
	AABB reach; // what the cards cover, stretched ones along their way
	for (uint32_t n = 0; n < count; n++) {
		const Puff &p = puffs[order[n].second];
		// Its neighbours' shade, from the world's axes to the card's (the shader builds the same frame).
		const Vector3 facing = (p_eye - p.position).normalized();
		Vector3 right = Vector3(0, 1, 0).cross(facing);
		right = right.length_squared() > 1e-4f ? right.normalized() : Vector3(1, 0, 0);
		const Vector3 up = facing.cross(right);
		const float c = Math::cos(p.angle), s = Math::sin(p.angle);
		const Vector3 axes[3] = { right * c + up * s, up * c - right * s, -facing };
		float shade[3];
		for (int a = 0; a < 3; a++) {
			float toward = 0.0f, away = 0.0f;
			for (int k = 0; k < 3; k++) {
				const float w = (float)(axes[a][k] * axes[a][k]);
				const bool positive = axes[a][k] >= 0.0f;
				toward += w * p.lit[positive ? k : k + 3];
				away += w * p.lit[positive ? k + 3 : k];
			}
			// Two values in one, below 2048: Compatibility keeps custom data as half floats, exact up to there.
			shade[a] = Math::round(toward * 44.0f) * 45.0f + Math::round(away * 44.0f);
		}
		// A top-hat plume of radius r has the mass and spread of a Gaussian of sigma r / 2.
		const float sigma = 0.5f * p.radius;
		const float size = sigma / SPRITE_SIGMA;
		// The card's half size across the slice, and along the way it goes.
		Vector3 along = p.velocity.length_squared() > 1e-6f ? p.velocity.normalized() : Vector3(0, 1, 0);
		const Vector3 cross = along.get_any_perpendicular();
		const Vector3 third = cross.cross(along) * size;
		const Vector3 first = cross * size;
		along *= size * p.stretch;
		const Vector3 half = along.abs() + Vector3(size, size, size) * float(Math::SQRT2);
		const AABB card(p.position - origin - half, half * 2.0f);
		reach = n == 0 ? card : reach.merge(card);
		float *r = w + n * STRIDE;
		const float row[STRIDE] = {
			(float)first.x, (float)along.x, (float)third.x, (float)(p.position.x - origin.x),
			(float)first.y, (float)along.y, (float)third.y, (float)(p.position.y - origin.y),
			(float)first.z, (float)along.z, (float)third.z, (float)(p.position.z - origin.z),
			p.angle, (float)p.variant, p.temperature / MAX(p_look.temperature_range, 1e-3f), p.depth / DEPTH_SCALE,
			shade[0], shade[1], shade[2], MAX(p.floor - (float)p.position.y, -1e4f)
		};
		memcpy(r, row, sizeof(row));
	}
	RS::get_singleton()->multimesh_set_buffer(multimesh->get_rid(), buffer);
	multimesh->set_visible_instance_count(count);
	instance->set_custom_aabb(reach);
	instance->set_transmittance_shadow_density(p_look.cast_shadows ? DEPTH_SCALE * shadow : 0.0f);
}

float FlowPuffs::sample(const Vector3 &p_position, bool p_temperature) const {
	float value = 0.0f;
	for (const Puff &p : puffs) {
		const float sigma = 0.5f * p.radius;
		const float d2 = p_position.distance_squared_to(p.position) / (sigma * sigma);
		if (d2 < 16.0f) {
			// The puff's gas spread as a Gaussian ball.
			const float amount = (p_temperature ? p.temperature : p.smoke) * p.volume;
			value += amount * Math::exp(-0.5f * d2) / (15.7496f * sigma * sigma * sigma); // (2 pi)^1.5
		}
	}
	return value;
}
