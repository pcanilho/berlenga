/**************************************************************************/
/*  weather_clouds.cpp                                                    */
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

#include "weather_clouds.h"

#include "weather_mountain_waves.h"

#include "core/io/image.h"
#include "core/math/math_funcs.h"
#include "core/object/worker_thread_pool.h"
#include "core/os/mutex.h"
#include "scene/resources/image_texture.h"

#include "modules/modules_enabled.gen.h" // MODULE_TERRAIN_DEFORM_ENABLED
#ifdef MODULE_TERRAIN_DEFORM_ENABLED
#include "modules/terrain_deform/world_cache.h"
#endif

namespace WeatherClouds {

namespace {

uint32_t hash_u(uint32_t p_h) {
	p_h ^= p_h >> 13;
	p_h *= 0x5bd1e995u;
	p_h ^= p_h >> 15;
	return p_h;
}

float smoothstep(float p_a, float p_b, float p_x) {
	const float t = CLAMP((p_x - p_a) / (p_b - p_a), 0.0f, 1.0f);
	return t * t * (3.0f - 2.0f * t);
}

// --- Tiling noise for the shape textures (made once). -------------------------------------------------

uint32_t hash3(int p_x, int p_y, int p_z) {
	return hash_u(uint32_t(p_x) * 0x8da6b343u ^ uint32_t(p_y) * 0xd8163841u ^ uint32_t(p_z) * 0xcb1ab31fu);
}

int wrap(int p_i, int p_period) {
	const int m = p_i % p_period;
	return m < 0 ? m + p_period : m;
}

// Perlin's improved gradient noise (2002), lattice wrapped every p_period cells; about -1..1.
float perlin(const Vector3 &p_p, int p_period) {
	static const float G[12][3] = { { 1, 1, 0 }, { -1, 1, 0 }, { 1, -1, 0 }, { -1, -1, 0 }, { 1, 0, 1 }, { -1, 0, 1 }, { 1, 0, -1 }, { -1, 0, -1 }, { 0, 1, 1 }, { 0, -1, 1 }, { 0, 1, -1 }, { 0, -1, -1 } };
	const int ix = int(Math::floor(p_p.x));
	const int iy = int(Math::floor(p_p.y));
	const int iz = int(Math::floor(p_p.z));
	const Vector3 f = p_p - Vector3(ix, iy, iz);
	auto fade = [](float t) { return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f); };
	const Vector3 u(fade(f.x), fade(f.y), fade(f.z));
	float c[2][2][2];
	for (int dz = 0; dz < 2; dz++) {
		for (int dy = 0; dy < 2; dy++) {
			for (int dx = 0; dx < 2; dx++) {
				const float *g = G[hash3(wrap(ix + dx, p_period), wrap(iy + dy, p_period), wrap(iz + dz, p_period)) % 12];
				c[dz][dy][dx] = g[0] * (f.x - dx) + g[1] * (f.y - dy) + g[2] * (f.z - dz);
			}
		}
	}
	auto lerp = [](float a, float b, float t) { return a + (b - a) * t; };
	const float y0 = lerp(lerp(c[0][0][0], c[0][0][1], u.x), lerp(c[0][1][0], c[0][1][1], u.x), u.y);
	const float y1 = lerp(lerp(c[1][0][0], c[1][0][1], u.x), lerp(c[1][1][0], c[1][1][1], u.x), u.y);
	return lerp(y0, y1, u.z);
}

// Worley cellular noise (1996), one feature point a cell, wrapped every p_period cells, inverted
// (1 at the points) so it makes the billows Nubis builds clouds from.
float worley(const Vector3 &p_p, int p_period) {
	const int ix = int(Math::floor(p_p.x));
	const int iy = int(Math::floor(p_p.y));
	const int iz = int(Math::floor(p_p.z));
	float best = 1e9f;
	for (int dz = -1; dz <= 1; dz++) {
		for (int dy = -1; dy <= 1; dy++) {
			for (int dx = -1; dx <= 1; dx++) {
				const uint32_t h = hash3(wrap(ix + dx, p_period), wrap(iy + dy, p_period), wrap(iz + dz, p_period));
				const Vector3 feature = Vector3(ix + dx, iy + dy, iz + dz) + Vector3((h & 1023u) / 1023.0f, ((h >> 10) & 1023u) / 1023.0f, ((h >> 20) & 1023u) / 1023.0f);
				best = MIN(best, (feature - p_p).length_squared());
			}
		}
	}
	return 1.0f - CLAMP(Math::sqrt(best), 0.0f, 1.0f);
}

// Alligator noise (Side Effects' anoise, which Nubis Cubed builds its wisps from): every cell's feature point
// has a random strength that falls off smoothly over one cell; the strongest contribution minus the second
// leaves scalloped ridges between the features. Wrapped every p_period cells, 0..1.
float alligator(const Vector3 &p_p, int p_period) {
	const int ix = int(Math::floor(p_p.x));
	const int iy = int(Math::floor(p_p.y));
	const int iz = int(Math::floor(p_p.z));
	float first = 0.0f;
	float second = 0.0f;
	for (int dz = -1; dz <= 1; dz++) {
		for (int dy = -1; dy <= 1; dy++) {
			for (int dx = -1; dx <= 1; dx++) {
				const uint32_t h = hash3(wrap(ix + dx, p_period), wrap(iy + dy, p_period), wrap(iz + dz, p_period));
				const Vector3 feature = Vector3(ix + dx, iy + dy, iz + dz) + Vector3((h & 1023u) / 1023.0f, ((h >> 10) & 1023u) / 1023.0f, ((h >> 20) & 1023u) / 1023.0f);
				const float t = CLAMP(1.0f - (feature - p_p).length(), 0.0f, 1.0f);
				const float c = (hash_u(h ^ 0x68e31da4u) & 1023u) / 1023.0f * t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
				if (c > first) {
					second = first;
					first = c;
				} else if (c > second) {
					second = c;
				}
			}
		}
	}
	return first - second;
}

// Curl noise (Bridson, Hourihan and Nordenstam, "Curl-Noise for Procedural Fluid Flow", SIGGRAPH 2007): the
// curl of three Perlin potentials, a divergence-free field that turns the alligator scallops into the curling
// wisps Nubis Cubed calls Curly-Alligator. Wrapped every p_period cells; about -1..1 a component.
Vector3 curl(const Vector3 &p_p, int p_period) {
	const float e = 0.02f;
	auto pot = [&](const Vector3 &q, int k) { return perlin(q + Vector3(17.3f, 41.9f, 7.1f) * float(k), p_period); };
	auto d = [&](int k, int axis) {
		Vector3 o;
		o[axis] = e;
		return (pot(p_p + o, k) - pot(p_p - o, k)) / (2.0f * e);
	};
	// curl (A, B, C) = (dC/dy - dB/dz, dA/dz - dC/dx, dB/dx - dA/dy)
	return Vector3(d(2, 1) - d(1, 2), d(0, 2) - d(2, 0), d(1, 0) - d(0, 1));
}

float remap(float p_v, float p_lo, float p_hi, float p_nlo, float p_nhi) {
	return p_nlo + (p_v - p_lo) * (p_nhi - p_nlo) / (p_hi - p_lo);
}

struct NoiseJob {
	int size = 0;
	bool detail = false;
	float *out = nullptr;

	void slice(uint32_t p_z, void *) {
		for (int y = 0; y < size; y++) {
			for (int x = 0; x < size; x++) {
				const Vector3 u = (Vector3(x, y, int(p_z)) + Vector3(0.5f, 0.5f, 0.5f)) / float(size);
				float v;
				if (detail) {
					// Worley at three frequencies, as Nubis's detail texture.
					v = worley(u * 4.0f, 4) * 0.625f + worley(u * 8.0f, 8) * 0.25f + worley(u * 16.0f, 16) * 0.125f;
				} else {
					// Perlin-Worley (Schneider 2015): Perlin fbm dilated by Worley, then carved by a Worley fbm.
					float pf = 0.0f;
					float amp = 1.0f;
					float norm = 0.0f;
					for (int o = 0; o < 4; o++) {
						const int period = 4 << o;
						pf += amp * perlin(u * float(period), period);
						norm += amp;
						amp *= 0.5f;
					}
					pf = CLAMP(pf / norm * 0.5f + 0.5f, 0.0f, 1.0f);
					const float w1 = worley(u * 4.0f, 4);
					const float w2 = worley(u * 8.0f, 8);
					const float w3 = worley(u * 16.0f, 16);
					const float wf = w1 * 0.625f + w2 * 0.25f + w3 * 0.125f;
					const float pw = CLAMP(remap(pf, wf - 1.0f, 1.0f, 0.0f, 1.0f), 0.0f, 1.0f);
					const float carve = w2 * 0.625f + w3 * 0.25f + worley(u * 32.0f, 32) * 0.125f;
					v = CLAMP(remap(pw, -(1.0f - carve), 1.0f, 0.0f, 1.0f), 0.0f, 1.0f);
				}
				out[(int(p_z) * size + y) * size + x] = v;
			}
		}
	}
};

// The detail texture of Nubis Cubed (Schneider, Advances 2023): four channels, low and high frequency
// Curly-Alligator wisps (r, g) and low and high frequency billows (b, a, inverted Worley), each tiling.
// The sky blends low to high frequency over the depth into the cloud and wisps to billows over height.
struct DetailJob {
	int size = 0;
	float *out = nullptr; // 4 floats a texel

	void slice(uint32_t p_z, void *) {
		for (int y = 0; y < size; y++) {
			for (int x = 0; x < size; x++) {
				const Vector3 u = (Vector3(x, y, int(p_z)) + Vector3(0.5f, 0.5f, 0.5f)) / float(size);
				// One curl field for both wisp channels, so the fine wisps curl with the coarse ones.
				const Vector3 c = curl(u * 4.0f, 4) * 0.035f;
				const Vector3 w = u + c;
				float *o = out + ((int(p_z) * size + y) * size + x) * 4;
				o[0] = alligator(w * 4.0f, 4) * 0.625f + alligator(w * 8.0f, 8) * 0.25f + alligator(w * 16.0f, 16) * 0.125f;
				o[1] = alligator(w * 12.0f, 12) * 0.625f + alligator(w * 24.0f, 24) * 0.25f + alligator(w * 48.0f, 48) * 0.125f;
				o[2] = worley(u * 4.0f, 4) * 0.625f + worley(u * 8.0f, 8) * 0.25f + worley(u * 16.0f, 16) * 0.125f;
				o[3] = worley(u * 12.0f, 12) * 0.625f + worley(u * 24.0f, 24) * 0.25f + worley(u * 48.0f, 48) * 0.125f;
			}
		}
	}
};

Mutex noise_mutex;
Vector<float> shape_data;
Ref<ImageTexture3D> shape_tex;
Ref<ImageTexture3D> detail_tex;

// Equalise every channel to an even spread over 0..1 (rank over count), so a cover threshold c keeps the
// share c of the noise: cover 0.4 then clouds about 40% of the sky.
void equalise(Vector<float> &r_data, int p_channels) {
	struct Ranked {
		float v;
		int i;
		bool operator<(const Ranked &p_other) const { return v < p_other.v; }
	};
	const int n = r_data.size() / p_channels;
	Vector<Ranked> ranked;
	ranked.resize(n);
	float *w = r_data.ptrw();
	for (int c = 0; c < p_channels; c++) {
		for (int i = 0; i < n; i++) {
			ranked.write[i] = { r_data[i * p_channels + c], i };
		}
		ranked.sort();
		for (int r = 0; r < n; r++) {
			w[ranked[r].i * p_channels + c] = float(r) / float(n - 1);
		}
	}
}

Vector<float> make_noise(int p_size, bool p_detail) {
	Vector<float> data;
	data.resize(p_size * p_size * p_size);
	NoiseJob job;
	job.size = p_size;
	job.detail = p_detail;
	job.out = data.ptrw();
	const WorkerThreadPool::GroupID g = WorkerThreadPool::get_singleton()->add_template_group_task(&job, &NoiseJob::slice, (void *)nullptr, p_size, -1, true, String("Cloud noise"));
	WorkerThreadPool::get_singleton()->wait_for_group_task_completion(g);
	equalise(data, 1);
	return data;
}

Vector<float> make_detail(int p_size) {
	Vector<float> data;
	data.resize(p_size * p_size * p_size * 4);
	DetailJob job;
	job.size = p_size;
	job.out = data.ptrw();
	const WorkerThreadPool::GroupID g = WorkerThreadPool::get_singleton()->add_template_group_task(&job, &DetailJob::slice, (void *)nullptr, p_size, -1, true, String("Cloud detail noise"));
	WorkerThreadPool::get_singleton()->wait_for_group_task_completion(g);
	equalise(data, 4);
	return data;
}

// With box-filtered mipmaps, so the sky can read far clouds at the scale of its steps. p_channels 1 (R8) or
// 4 (RGBA8), interleaved.
Ref<ImageTexture3D> make_texture(const Vector<float> &p_data, int p_size, int p_channels = 1) {
	const Image::Format format = p_channels == 4 ? Image::FORMAT_RGBA8 : Image::FORMAT_R8;
	const int nc = p_channels;
	Vector<Ref<Image>> slices;
	Vector<float> level = p_data;
	int size = p_size;
	while (size >= 1) {
		for (int z = 0; z < size; z++) {
			Vector<uint8_t> bytes;
			bytes.resize(size * size * nc);
			for (int i = 0; i < size * size * nc; i++) {
				bytes.write[i] = uint8_t(CLAMP(int(level[z * size * size * nc + i] * 255.0f + 0.5f), 0, 255));
			}
			slices.push_back(Image::create_from_data(size, size, false, format, bytes));
		}
		if (size == 1) {
			break;
		}
		const int half = size / 2;
		Vector<float> next;
		next.resize(half * half * half * nc);
		for (int z = 0; z < half; z++) {
			for (int y = 0; y < half; y++) {
				for (int x = 0; x < half; x++) {
					for (int c = 0; c < nc; c++) {
						float s = 0.0f;
						for (int k = 0; k < 8; k++) {
							s += level[(((2 * z + (k >> 2)) * size + 2 * y + ((k >> 1) & 1)) * size + 2 * x + (k & 1)) * nc + c];
						}
						next.write[((z * half + y) * half + x) * nc + c] = s * 0.125f;
					}
				}
			}
		}
		level = next;
		size = half;
	}
	Ref<ImageTexture3D> tex;
	tex.instantiate();
	tex->create(format, p_size, p_size, p_size, true, slices);
	return tex;
}

// Trilinear, wrapped, as the sky's repeat sampler.
float sample_tiled(const Vector<float> &p_data, int p_size, const Vector3 &p_uvw) {
	const Vector3 p = p_uvw * float(p_size) - Vector3(0.5f, 0.5f, 0.5f);
	const int x0 = int(Math::floor(p.x));
	const int y0 = int(Math::floor(p.y));
	const int z0 = int(Math::floor(p.z));
	const Vector3 t = p - Vector3(x0, y0, z0);
	const float *d = p_data.ptr();
	auto at = [&](int x, int y, int z) { return d[(wrap(z, p_size) * p_size + wrap(y, p_size)) * p_size + wrap(x, p_size)]; };
	auto lerp = [](float a, float b, float s) { return a + (b - a) * s; };
	const float c00 = lerp(at(x0, y0, z0), at(x0 + 1, y0, z0), t.x);
	const float c10 = lerp(at(x0, y0 + 1, z0), at(x0 + 1, y0 + 1, z0), t.x);
	const float c01 = lerp(at(x0, y0, z0 + 1), at(x0 + 1, y0, z0 + 1), t.x);
	const float c11 = lerp(at(x0, y0 + 1, z0 + 1), at(x0 + 1, y0 + 1, z0 + 1), t.x);
	return lerp(lerp(c00, c10, t.y), lerp(c01, c11, t.y), t.z);
}

} // namespace

// --- The cover noise of the weather map (not tiling: a hashed lattice). ----------------------------

float hash2(int p_x, int p_y) {
	return float(hash_u(uint32_t(p_x) * 0x8da6b343u ^ uint32_t(p_y) * 0xd8163841u) & 0xffffffu) / float(0xffffff);
}

float value_noise(Vector2 p_p) {
	const float fx = Math::floor(p_p.x);
	const float fy = Math::floor(p_p.y);
	const int ix = int(fx);
	const int iy = int(fy);
	float tx = p_p.x - fx;
	float ty = p_p.y - fy;
	tx = tx * tx * (3.0f - 2.0f * tx);
	ty = ty * ty * (3.0f - 2.0f * ty);
	const float a = hash2(ix, iy);
	const float b = hash2(ix + 1, iy);
	const float c = hash2(ix, iy + 1);
	const float d = hash2(ix + 1, iy + 1);
	return Math::lerp(Math::lerp(a, b, tx), Math::lerp(c, d, tx), ty);
}

// Quilez's fbm rotation (36.87 degrees, an angle whose multiples never line up again): each octave's
// lattice turned against the last and against the world's axes, so no grid shows through.
Vector2 rotate_lattice(Vector2 p_p) {
	return Vector2(0.8f * p_p.x - 0.6f * p_p.y, 0.6f * p_p.x + 0.8f * p_p.y);
}

// Clouds that form and clear (docs/ideas/weather.md, step 3e): each octave of the cover noise moves through
// time as a stack of independent slices, blended by smoothstep from one to the next. The blend keeps the noise's
// spread (Heitz and Neyret 2018, variance-preserving blending: divide by the length of the weights), so the sky
// does not grow flatter halfway between slices and cover still means share of sky. Octave o turns over in
// lifetime * 2.03^(-2o/3): smaller eddies live shorter (Kolmogorov, t ~ l^(2/3)).
constexpr float EVOLVE_OCTAVE_RATE = 1.6031f; // 2.03^(2/3)

Vector2 evolve_slice_offset(int p_slice, int p_octave) {
	return Vector2(hash2(p_slice, 7 + p_octave), hash2(p_slice, 13 + p_octave)) * 4096.0f;
}

float evolving_value_noise(Vector2 p_q, float p_time, int p_octave) {
	const float k = Math::floor(p_time);
	const int ki = int(k);
	const float w = smoothstep(0.0f, 1.0f, p_time - k);
	const float a = value_noise(p_q + evolve_slice_offset(ki, p_octave)) - 0.5f;
	const float b = value_noise(p_q + evolve_slice_offset(ki + 1, p_octave)) - 0.5f;
	const float len = Math::sqrt((1.0f - w) * (1.0f - w) + w * w);
	return CLAMP(0.5f + (a * (1.0f - w) + b * w) / len, 0.0f, 1.0f);
}

CoverNoiseFrame cover_noise_frame(Vector2 p_drift, float p_scale, float p_evolve) {
	CoverNoiseFrame f;
	f.drift = p_drift;
	f.scale = MAX(p_scale, 1.0f);
	f.evolve = p_evolve >= 0.0f;
	float rate = 1.0f;
	for (int o = 0; o < 4; o++) {
		if (f.evolve) {
			// As evolving_value_noise: the two slices either side of the octave's time and the blend between them.
			const float t = p_evolve * rate + 0.37f * o;
			const float k = Math::floor(t);
			const int ki = int(k);
			f.w[o] = smoothstep(0.0f, 1.0f, t - k);
			f.offset_a[o] = evolve_slice_offset(ki, o);
			f.offset_b[o] = evolve_slice_offset(ki + 1, o);
			f.len[o] = Math::sqrt((1.0f - f.w[o]) * (1.0f - f.w[o]) + f.w[o] * f.w[o]);
		}
		rate *= EVOLVE_OCTAVE_RATE;
	}
	return f;
}

float cover_noise(const CoverNoiseFrame &p_frame, Vector2 p_xz) {
	const Vector2 p = (p_xz - p_frame.drift) / p_frame.scale;
	float v = 0.0f;
	float amp = 0.5f;
	float norm = 0.0f;
	Vector2 q = rotate_lattice(p);
	for (int o = 0; o < 4; o++) {
		const Vector2 qo = q + Vector2(17.1f * o, 31.7f * o);
		float n;
		if (p_frame.evolve) {
			const float w = p_frame.w[o];
			const float a = value_noise(qo + p_frame.offset_a[o]) - 0.5f;
			const float b = value_noise(qo + p_frame.offset_b[o]) - 0.5f;
			n = CLAMP(0.5f + (a * (1.0f - w) + b * w) / p_frame.len[o], 0.0f, 1.0f);
		} else {
			n = value_noise(qo);
		}
		v += amp * n;
		norm += amp;
		amp *= 0.5f;
		q = rotate_lattice(q) * 2.03f;
	}
	return v / norm;
}

float cover_noise(Vector2 p_xz, Vector2 p_drift, float p_scale, float p_evolve) {
	return cover_noise(cover_noise_frame(p_drift, p_scale, p_evolve), p_xz);
}

Vector2 wind_stretch(Vector2 p_xz, Vector2 p_drift, Vector2 p_dir, float p_stretch) {
	if (p_stretch <= 1.0f) {
		return p_xz;
	}
	const Vector2 q = p_xz - p_drift;
	return p_xz + p_dir * (q.dot(p_dir) * (1.0f / p_stretch - 1.0f));
}

Vector2 wind_stretch(const State &p_state, Vector2 p_xz) {
	return wind_stretch(p_xz, p_state.drift, p_state.stretch_dir, p_state.stretch);
}

// --- The density. ---------------------------------------------------------------------------------

float top_height(const State &p_state, float p_type) {
	return p_state.thickness * Math::lerp(0.25f, 1.0f, smoothstep(0.0f, 0.7f, p_type)) * (1.0f + 4.0f * smoothstep(0.8f, 1.0f, p_type));
}

void State::update_top_max() {
	float t = type;
	base_min = base_height - (scud > 0.0f ? SCUD_DEPTH : BASE_SAG);
	top_max = base_height + top_height(*this, t);
	for (int i = 0; i < storm_count; i++) {
		t = MAX(t, storms[i][3] * storm_deep[i]); // the cumulonimbus body's height (storm_body_at)
		// The cells round a storm, shower or ridge cumulus take the type it raises (cover_type_at, at their middles):
		// the march reaches their tops (it stopped at the sky's own type's, slicing a ridge cumulus into a flat slab).
		top_max = MAX(top_max, (storm_base[i] > 0.0f ? storm_base[i] : base_height) + top_height(*this, MAX(type, storm_type[i] * storms[i][3])));
		if (storm_base[i] > 0.0f) {
			base_min = MIN(base_min, storm_base[i] - BASE_SAG);
			top_max = MAX(top_max, storm_base[i] + top_height(*this, MAX(type, storms[i][3] * storm_deep[i])));
		}
		if (storm_outflow[i] > 0.0f) {
			base_min = MIN(base_min, (storm_base[i] > 0.0f ? storm_base[i] : base_height) - SHELF_DROP);
		}
	}
	if (lake_params.x > 0.0f) {
		t = MAX(t, 0.75f);
	}
	top_max = MAX(top_max, base_height + top_height(*this, t));
}

// A shelf cloud (arcus) on a storm's gust front: the outflow's cold air undercuts the warm moist inflow ahead
// of the storm and lifts it to saturation below the storm's base, so a wedge of cloud hangs lower along the
// front's leading edge, sharp at the front and rising back into the storm's base (Doswell 1985; WMO
// International Cloud Atlas, arcus). The front runs out ahead of the rain core by the outflow (1.1 core radii
// plus 0.04 per m/s), on the side the storm moves toward (WeatherMap3D steers storms with the wind at about 1 km).
float shelf_drop(const State &p_state, int p_storm, Vector2 p_xz) {
	const float out = p_state.storm_outflow[p_storm];
	if (out <= 0.0f) {
		return 0.0f;
	}
	const float *s = p_state.storms[p_storm];
	const Vector2 d(p_xz.x - s[0], p_xz.y - s[1]);
	const float rr = d.length();
	if (rr < 1.0f) {
		return 0.0f;
	}
	// Hung under the storm's base: from under the tower (0.85 core radii) it slopes down to its leading edge just
	// ahead of the tower's base (1.45 radii plus 0.02 per m/s of outflow), sharp there. A ring further out read as a
	// floating halo round the tower.
	const float x = rr / s[2];
	// The gust front bulges and lags along its length (outflow surges a kilometre or so apart): its edge wanders 0.25
	// radii in and out, so the arc is not a turned saucer.
	// Kept close under the tower's base and to the front's middle (about 45 degrees each way): wider and further out,
	// seen level from afar it read as a flat plate round the storm's base.
	const float g = 1.3f + 0.015f * MIN(out, 15.0f) + 0.4f * (value_noise(d / 1500.0f + Vector2(41.7f, 13.9f)) - 0.5f);
	const float arc = smoothstep(0.45f, 0.85f, d.dot(p_state.storm_dir) / rr);
	const float wedge = smoothstep(0.8f, g - 0.05f, x) * (1.0f - smoothstep(g - 0.05f, g + 0.04f, x));
	// Its underside lumpy (the gust front lifts the air in surges): an even sheet read as a cut plate.
	const float lumps = 0.6f + 0.4f * value_noise(d / 700.0f + Vector2(5.3f, 27.1f));
	return SHELF_DROP * MIN(out / 15.0f, 1.0f) * s[3] * arc * wedge * lumps;
}

float base_at(const State &p_state, Vector2 p_xz) {
	float b = p_state.base_height;
	for (int i = 0; i < p_state.storm_count; i++) {
		if (p_state.storm_base[i] <= 0.0f) {
			continue;
		}
		const float *s = p_state.storms[i];
		const float dx = p_xz.x - s[0];
		const float dz = p_xz.y - s[1];
		// Level out to about four times the shield's radius, where its fall-off (cover_type_at, without its growth: a
		// cloud fading out keeps its base) has left under a percent of cover: a base following the fall-off itself
		// sloped the cap's edges down to the map's base. Beyond, the step is under clouds too thin to show it.
		const float g = Math::exp(-(dx * dx + dz * dz) / (s[2] * s[2]) / (1.6f * 1.6f));
		b = Math::lerp(b, p_state.storm_base[i], smoothstep(0.005f, 0.1f, g));
	}
	for (int i = 0; i < p_state.storm_count; i++) {
		b -= shelf_drop(p_state, i, p_xz);
	}
	return b;
}

// How much of the cover over p_xz a cumulus-type storm (a ridge cumulus, a shower: storm_type under 0.85) raises: its
// fall-off as cover_type_at's, at full strength.
float cumulus_storm_share(const State &p_state, Vector2 p_xz) {
	float c = 0.0f;
	for (int i = 0; i < p_state.storm_count; i++) {
		if (p_state.storm_type[i] >= 0.85f) {
			continue;
		}
		const float *s = p_state.storms[i];
		const float x2 = ((p_xz.x - s[0]) * (p_xz.x - s[0]) + (p_xz.y - s[1]) * (p_xz.y - s[1])) / (s[2] * s[2]);
		c = MAX(c, MIN(Math::exp(-x2 / (1.6f * 1.6f)) * 4.0f, 1.0f));
	}
	return c;
}

// The lowest and highest base the cells within p_reach of p_xz sit on (each reads base_at at its middle): the map's
// base, and each storm's own base wherever its levelling reaches (four shield radii, as base_at).
Vector2 base_range(const State &p_state, Vector2 p_xz, float p_base, float p_reach) {
	Vector2 r(MIN(p_base, p_state.base_height), MAX(p_base, p_state.base_height));
	for (int i = 0; i < p_state.storm_count; i++) {
		if (p_state.storm_base[i] <= 0.0f) {
			continue;
		}
		const float *s = p_state.storms[i];
		if (Vector2(p_xz.x - s[0], p_xz.y - s[1]).length() - p_reach < 3.7f * s[2]) {
			r.x = MIN(r.x, p_state.storm_base[i]);
			r.y = MAX(r.y, p_state.storm_base[i]);
		}
	}
	return r;
}

// A channel of one cover map at uv (0..1), filtered as the sky's linear sampler.
static float cover_map_texel(const float *p_data, int p_n, Vector2 p_uv, int p_channel) {
	const float x = p_uv.x * p_n - 0.5f;
	const float y = p_uv.y * p_n - 0.5f;
	const int x0 = CLAMP(int(Math::floor(x)), 0, p_n - 1);
	const int y0 = CLAMP(int(Math::floor(y)), 0, p_n - 1);
	const int x1 = MIN(x0 + 1, p_n - 1);
	const int y1 = MIN(y0 + 1, p_n - 1);
	const float fx = CLAMP(x - Math::floor(x), 0.0f, 1.0f);
	const float fy = CLAMP(y - Math::floor(y), 0.0f, 1.0f);
	const float a = Math::lerp(p_data[(y0 * p_n + x0) * 2 + p_channel], p_data[(y0 * p_n + x1) * 2 + p_channel], fx);
	const float b = Math::lerp(p_data[(y1 * p_n + x0) * 2 + p_channel], p_data[(y1 * p_n + x1) * 2 + p_channel], fx);
	return Math::lerp(a, b, fy);
}

// The two cover noises from the cover map (wc_cover_map in the shader): false outside either bake or with none.
static bool cover_map_read(const State &p_state, Vector2 p_xz, Vector2 &r_n) {
	const int n = p_state.cover_map_n;
	if (n < 2 || p_state.cover_map_size <= 0.0f || p_state.cover_map_a.size() != n * n * 2 || p_state.cover_map_b.size() != n * n * 2) {
		return false;
	}
	const Vector2 qv = wind_stretch(p_state, p_xz) - p_state.drift;
	const Vector2 qu = p_xz - p_state.drift;
	const float inv = 1.0f / p_state.cover_map_size;
	const Vector4 &ra = p_state.cover_map_a_rect;
	const Vector4 &rb = p_state.cover_map_b_rect;
	const Vector2 av = Vector2(qv.x - ra.x, qv.y - ra.y) * inv;
	const Vector2 au = Vector2(qu.x - ra.z, qu.y - ra.w) * inv;
	const Vector2 bv = Vector2(qv.x - rb.x, qv.y - rb.y) * inv;
	const Vector2 bu = Vector2(qu.x - rb.z, qu.y - rb.w) * inv;
	const float m = 0.5f / n; // half a texel in from the edges, where the filter would clamp
	const float lo = MIN(MIN(MIN(av.x, av.y), MIN(au.x, au.y)), MIN(MIN(bv.x, bv.y), MIN(bu.x, bu.y)));
	const float hi = MAX(MAX(MAX(av.x, av.y), MAX(au.x, au.y)), MAX(MAX(bv.x, bv.y), MAX(bu.x, bu.y)));
	if (lo < m || hi > 1.0f - m) {
		return false;
	}
	const float *a = p_state.cover_map_a.ptr();
	const float *b = p_state.cover_map_b.ptr();
	const float w = p_state.cover_map_blend;
	r_n.x = Math::lerp(cover_map_texel(a, n, av, 0), cover_map_texel(b, n, bv, 0), w);
	r_n.y = Math::lerp(cover_map_texel(a, n, au, 1), cover_map_texel(b, n, bu, 1), w);
	return true;
}

Vector2 cover_type_at(const State &p_state, Vector2 p_xz) {
	float cover = p_state.cover;
	float t = p_state.type;
	// The noises from the cover map where the sky reads it: the CPU's clouds (the cloud shadows, the light grid, the
	// density queries) then match the sky's, at two filtered reads where the noises were most of the bakes' time.
	Vector2 nm;
	const bool mapped = cover_map_read(p_state, p_xz, nm);
	if (p_state.variation > 0.0f) {
		// The patches vary with the cover, not by a fixed amount: a 0.1 sky with 0.35 of variation had
		// stretches at 0.45 that filled half a clear sky.
		cover = CLAMP(cover + ((mapped ? float(nm.x) : cover_noise(wind_stretch(p_state, p_xz), p_state.drift, p_state.cover_scale, p_state.evolve)) - 0.5f) * 2.0f * p_state.variation * MIN(1.0f, 2.5f * cover), 0.0f, 1.0f);
	}
	// Clusters (wc_cover_type in the shader): the threshold wanders by cloud-sized patches, so neighbouring clouds
	// come out large and merged or small and few, not a field of puffs all one size. Overcast decks keep theirs.
	cover = CLAMP(cover * Math::lerp(CLAMP(1.0f + 4.0f * ((mapped ? float(nm.y) : cover_noise(p_xz + Vector2(5311.0f, 2719.0f), p_state.drift, p_state.shape_scale * 1.3f, p_state.evolve)) - 0.5f), 0.15f, 1.9f), 1.0f, smoothstep(0.5f, 0.85f, cover)), 0.0f, 1.0f);
	for (int i = 0; i < p_state.storm_count; i++) {
		const float *s = p_state.storms[i];
		const float dx = p_xz.x - s[0];
		const float dz = p_xz.y - s[1];
		const float x2 = (dx * dx + dz * dz) / (s[2] * s[2]);
		const float wide = Math::exp(-x2 / (1.6f * 1.6f)) * s[3];
		cover = 1.0f - (1.0f - cover) * (1.0f - wide);
		t = MAX(t, p_state.storm_type[i] * wide);
		// The shelf: one continuous wedge (the lifted inflow condenses all along the front), under the storm's own
		// tower, which it is part of.
		cover = MAX(cover, 0.95f * shelf_drop(p_state, i, p_xz) / SHELF_DROP);
	}
	// Lake-effect convection: cumulus congestus to the capping inversion along its bands (cover to 0.8: the cells
	// stay apart enough for the base to keep its texture).
	const float lake = lake_effect_at(p_state, p_xz);
	if (lake > 0.0f) {
		cover = 1.0f - (1.0f - cover) * (1.0f - 0.8f * lake);
		t = MAX(t, 0.75f * lake);
	}
	return Vector2(cover, t);
}

// Lake-effect snow (Niziol et al. 1995; Laird, Kristovich and Walsh 2003): convection over the water grows with the fetch
// (cloud from about 10 km of open water, full from 50), and organises by the wind over the longest fetch, U / L: a
// single intense band along the fetch's axis (0.02 to 0.06 m/s per km), wind-parallel rolls (horizontal roll
// convection, spaced 2.5 to 3 times the convective layer's depth; Kristovich 1993) above 0.11.
float lake_effect_at(const float *p_field, int p_n, Vector2 p_corner, float p_size, const Vector4 &p_params, Vector2 p_dir, Vector2 p_xz) {
	if (p_n < 2 || p_params.x <= 0.0f || p_size <= 0.0f) {
		return 0.0f;
	}
	const Vector2 uv = (p_xz - p_corner) / p_size;
	if (uv.x <= 0.0f || uv.y <= 0.0f || uv.x >= 1.0f || uv.y >= 1.0f) {
		return 0.0f;
	}
	// Cubic B-spline across the cells, as the shader's wc_lake_effect() (bilinear drew the band's edge as straight runs).
	const float fx = CLAMP(uv.x * p_n - 0.5f, 0.0f, float(p_n - 1));
	const float fz = CLAMP(uv.y * p_n - 0.5f, 0.0f, float(p_n - 1));
	const int x0 = int(Math::floor(fx));
	const int z0 = int(Math::floor(fz));
	const float tx = fx - x0;
	const float tz = fz - z0;
	float wx[4];
	float wz[4];
	const float t[2] = { tx, tz };
	for (int a = 0; a < 2; a++) {
		const float f = t[a];
		const float f2 = f * f;
		const float f3 = f2 * f;
		float *w = a == 0 ? wx : wz;
		w[0] = (1.0f - 3.0f * f + 3.0f * f2 - f3) / 6.0f;
		w[1] = (4.0f - 6.0f * f2 + 3.0f * f3) / 6.0f;
		w[2] = (1.0f + 3.0f * f + 3.0f * f2 - 3.0f * f3) / 6.0f;
		w[3] = f3 / 6.0f;
	}
	float v[2] = { 0.0f, 0.0f };
	for (int j = 0; j < 4; j++) {
		const int z = CLAMP(z0 - 1 + j, 0, p_n - 1);
		for (int i = 0; i < 4; i++) {
			const int x = CLAMP(x0 - 1 + i, 0, p_n - 1);
			const float w = wx[i] * wz[j];
			v[0] += w * p_field[(z * p_n + x) * 2];
			v[1] += w * p_field[(z * p_n + x) * 2 + 1];
		}
	}
	const float grow = p_params.x * smoothstep(10.0f, 50.0f, v[0]);
	if (grow <= 0.0f) {
		return 0.0f;
	}
	const float along = p_xz.dot(p_dir);
	const float across = p_xz.dot(Vector2(-p_dir.y, p_dir.x));
	const float lambda = MAX(p_params.z, 500.0f);
	// Rolls wander across the wind and break along it every 20 km or so.
	const float rolls = 0.5f + 0.5f * Math::cos(float(Math::TAU) * across / lambda + 6.0f * (value_noise(Vector2(along / 20000.0f, across / (2.0f * lambda))) - 0.5f));
	const float band = smoothstep(0.7f, 0.97f, v[1]);
	const float pattern = Math::lerp(band, rolls, float(p_params.y)) + 0.25f * (value_noise(p_xz / 6000.0f + Vector2(17.3f, 5.1f)) - 0.5f);
	return grow * smoothstep(0.4f, 0.8f, pattern);
}

float lake_effect_at(const State &p_state, Vector2 p_xz) {
	if (p_state.lake_n < 2 || p_state.lake_field.size() < p_state.lake_n * p_state.lake_n * 2) {
		return 0.0f;
	}
	return lake_effect_at(p_state.lake_field.ptr(), p_state.lake_n, p_state.lake_corner, p_state.lake_size, p_state.lake_params, p_state.lake_dir, p_xz);
}

float storm_column_type(const State &p_state, Vector2 p_xz) {
	float t = 0.0f;
	for (int i = 0; i < p_state.storm_count; i++) {
		const float *s = p_state.storms[i];
		const float g = s[3] * p_state.storm_deep[i];
		if (g <= 0.01f) {
			continue;
		}
		// The body's radius as storm_body_at() takes it, so the anvil's whole reach is in the tall column.
		const float r = MAX(s[2], 0.3f * top_height(p_state, 1.0f) * g * Math::lerp(0.45f, 1.0f, smoothstep(-10.0f, 20.0f, p_state.air_t0)));
		const Vector2 ac = Vector2(s[0], s[1]) + p_state.high_dir * (3.2f * r);
		t = MAX(t, g * (1.0f - smoothstep(5.0f, 5.6f, (p_xz - ac).length() / r)));
		t = MAX(t, 0.95f * g * (1.0f - smoothstep(3.0f, 3.4f, (p_xz - Vector2(s[0], s[1])).length() / r))); // the flanking line
	}
	return t;
}

// Cirrus patches: the cover noise at the high layer's own scale and drift, thresholded as the low cover is;
// plus each storm's anvil, spread downwind of its core along the wind aloft (an anvil reaches several times
// a cell's core radius downwind, so the shield arrives hours before the rain). wc_high_cover in the sky.
float high_cover_at(const State &p_state, Vector2 p_xz) {
	float c = 0.0f;
	if (p_state.high_cover > 0.001f) {
		const float n = cover_noise(p_xz + Vector2(9137.0f, 3301.0f), p_state.high_drift, p_state.high_scale, p_state.evolve);
		c = CLAMP((n - (1.0f - p_state.high_cover)) / MAX(p_state.high_cover, 0.001f) * 1.5f, 0.0f, 1.0f) * MIN(1.0f, 2.0f * p_state.high_cover);
	}
	for (int i = 0; i < p_state.storm_count; i++) {
		const float *s = p_state.storms[i];
		// The anvil's cirrus beyond the anvil: the ice it sheds thins downwind into a shield (Lilly 1988), from where
		// the anvil body ends (storm_body_at: 5 to 7 body radii) outward. Centred under the anvil it lay as a streaked
		// sheet beneath it, a collar round the tower.
		const float g = s[3] * p_state.storm_deep[i];
		if (g <= 0.01f) {
			continue;
		}
		const float r = MAX(s[2], 0.3f * top_height(p_state, 1.0f) * g * Math::lerp(0.45f, 1.0f, smoothstep(-10.0f, 20.0f, p_state.air_t0)));
		const Vector2 d = p_xz - Vector2(s[0], s[1]);
		const float a = d.dot(p_state.high_dir) / r;
		const float x2 = (d - p_state.high_dir * (7.0f * r)).length_squared() / (16.0f * r * r);
		c = 1.0f - (1.0f - c) * (1.0f - Math::exp(-x2) * smoothstep(4.0f, 6.5f, a) * g);
	}
	return c;
}

float high_tau_at(const State &p_state, Vector2 p_xz) {
	return high_cover_at(p_state, p_xz) * p_state.high_tau;
}

// Altocumulus patches: the cover noise at the mid layer's own scale and drift, thresholded as the low cover is;
// plus a band round each storm's anvil (mid-level cloud spreads from a storm's outflow too). wc_mid_cover in the
// sky.
// The mid layer's cover read through a warp of about a kilometre (in the layer's drifting frame): value noise near a
// thin cover's threshold has square, lattice-aligned peaks, and the altocumulus patches came out as rectangles.
static Vector2 mid_warp(Vector2 p_q) {
	return 1200.0f * (Vector2(value_noise(p_q / 3000.0f + Vector2(1.3f, 7.1f)), value_noise(p_q / 3000.0f + Vector2(6.2f, 2.8f))) - Vector2(0.5f, 0.5f));
}

float mid_cover_at(const State &p_state, Vector2 p_xz) {
	float c = 0.0f;
	if (p_state.mid_cover > 0.001f) {
		const float n = cover_noise(p_xz + mid_warp(p_xz - p_state.mid_drift) + Vector2(4721.0f, 8363.0f), p_state.mid_drift, p_state.mid_scale, p_state.evolve);
		c = CLAMP((n - (1.0f - p_state.mid_cover)) / MAX(p_state.mid_cover, 0.001f) * 1.5f, 0.0f, 1.0f) * MIN(1.0f, 2.0f * p_state.mid_cover);
	}
	for (int i = 0; i < p_state.storm_count; i++) {
		const float *s = p_state.storms[i];
		const Vector2 centre = Vector2(s[0], s[1]) + p_state.high_dir * (1.2f * s[2]);
		const float x2 = (p_xz - centre).length_squared() / (4.0f * s[2] * s[2]);
		c = 1.0f - (1.0f - c) * (1.0f - 0.6f * Math::exp(-x2) * s[3]);
	}
	return c;
}

float mid_tau_at(const State &p_state, Vector2 p_xz) {
	return mid_cover_at(p_state, p_xz) * p_state.mid_tau;
}

// The shape noise is stretched twice vertically, so a column through the layer sees about one
// value of it: the share of sky the clouds cover then follows the cover setting, and the height
// profile, not the noise, shapes bases and tops.
//
// The shape noise is one tile, shape_scale wide, so read once it brings the same clouds back every
// tile, in a grid seen to the horizon. It is read twice instead: once turned 36.87 degrees against
// the world's axes, once turned twice that and 1.618 times larger. The two tiles' periods have an
// irrational ratio, so their sum never repeats (the aperiodic tiling idea of Wang tiles and of
// Quilez's "texture repetition", with two lookups). The sum of two even values is triangular; its
// CDF evens it out again, so cover still means share of sky.
constexpr float SHAPE_SECOND = 0.618034f; // the second read's frequency against the first

Vector2 rotate_shape_a(Vector2 p_p) {
	return rotate_lattice(p_p);
}

Vector2 rotate_shape_b(Vector2 p_p) {
	return rotate_lattice(rotate_lattice(p_p)) * SHAPE_SECOND + Vector2(0.37f, 0.71f);
}

constexpr float SHAPE_LARGE = 0.381966f; // the large clouds' read's frequency against the first

// (1 - w) a + w b of two even values, evened out again by its CDF (a trapezoid): cover still means share of sky.
float even_mix(float p_a, float p_b, float p_w) {
	const float x = (1.0f - p_w) * p_a + p_w * p_b;
	const float lo = MIN(p_w, 1.0f - p_w);
	const float hi = MAX(p_w, 1.0f - p_w);
	if (lo < 1e-4f) {
		return x;
	}
	if (x < lo) {
		return x * x / (2.0f * lo * hi);
	}
	if (x > hi) {
		return 1.0f - (1.0f - x) * (1.0f - x) / (2.0f * lo * hi);
	}
	return (x - 0.5f * lo) / hi;
}

float even_sum(float p_a, float p_b) {
	const float s = p_a + p_b;
	return s < 1.0f ? 0.5f * s * s : 1.0f - 0.5f * (2.0f - s) * (2.0f - s);
}

Vector3 shape_coord(const State &p_state, const Vector3 &p_pos) {
	const Vector2 xz = rotate_shape_a(Vector2(p_pos.x - p_state.drift.x, p_pos.z - p_state.drift.y) / p_state.shape_scale);
	return Vector3(xz.x, p_pos.y * 0.7f / p_state.shape_scale, xz.y);
}

float shape_at(const State &p_state, const Vector3 &p_pos) {
	const Vector2 p = (wind_stretch(p_state, Vector2(p_pos.x, p_pos.z)) - p_state.drift) / p_state.shape_scale;
	const float y = p_pos.y * 0.7f / p_state.shape_scale;
	const Vector2 a = rotate_shape_a(p);
	const Vector2 b = rotate_shape_b(p);
	const Vector<float> &noise = shape_noise();
	// The second read slides against the first (step 3e), so their sum, the clouds, change shape. A slide across
	// keeps the share of sky: each read still averages over the whole tile's area (rising through the tile did
	// not, since one height slice of a 128^3 tile differs from the next and the whole sky pulsed with it).
	const float n = even_sum(sample_tiled(noise, SHAPE_SIZE, Vector3(a.x, y, a.y)), sample_tiled(noise, SHAPE_SIZE, Vector3(b.x + p_state.shift.x, y * SHAPE_SECOND + 0.53f, b.y + p_state.shift.y)));
	if (p_state.size_mix <= 0.0f) {
		return n;
	}
	// Large clouds among the small (wc_shape in the shader): a third read 2.618 times larger, weighted by a slow noise.
	const Vector2 c = rotate_lattice(Vector2(-p.y, p.x)) * SHAPE_LARGE + Vector2(0.19f, 0.83f);
	const float nc = sample_tiled(noise, SHAPE_SIZE, Vector3(c.x - p_state.shift.y, y * SHAPE_LARGE + 0.29f, c.y + p_state.shift.x));
	const float w = p_state.size_mix * 0.75f * smoothstep(0.25f, 0.75f, value_noise(p * 0.31f + Vector2(41.3f, 17.9f)));
	return even_mix(n, nc, w);
}

Vector2 shear_offset(const State &p_state, float p_y, float p_base) {
	const float z = MAX(p_y - p_base, 0.0f) / MAX(p_state.thickness, 1.0f);
	return p_state.shear * MIN(z * z, 9.0f);
}

Vector2 shear_offset(const State &p_state, float p_y) {
	return shear_offset(p_state, p_y, p_state.base_height);
}

// Cumulus as single clouds (wc_cells in the shader). A grid of cells, cell_size across, each holding at most one
// cloud: a jittered centre, a size from a skewed draw (many small, a few large: Plank 1969's size spectrum), a
// height growing with its width, and a body that is straight-sided low down and domed above (a cumulus' profile).
// The cell holds a cloud with a probability that follows the local cover, which the cover noise and the cluster
// noise vary (cover_type_at): clouds come in groups with clear sky between. Returns the strongest cloud's
// envelope, 0 outside to 1 a third of a radius in; the shape noise then carves it. Cutting one continuous noise
// at one threshold made shapeless blobs, every top at one height, far rows of stacked pancakes.
// The cloud type over p_xz as cover_type_at() raises it (storms, showers, ridge cumulus, lake-effect bands), with each
// storm's falloff moved p_reach metres out: read at a cell's middle it gives that cloud one height; with a reach of
// the cells' own (3 cells) it bounds every cloud whose middle is near.
float type_at(const State &p_state, Vector2 p_xz, float p_reach) {
	float t = p_state.type;
	for (int i = 0; i < p_state.storm_count; i++) {
		const float *s = p_state.storms[i];
		const float d = MAX(Vector2(p_xz.x - s[0], p_xz.y - s[1]).length() - p_reach, 0.0f);
		t = MAX(t, p_state.storm_type[i] * Math::exp(-(d * d) / (s[2] * s[2]) / (1.6f * 1.6f)) * s[3]);
	}
	const float lake = lake_effect_at(p_state, p_xz);
	return lake > 0.0f ? MAX(t, 0.75f * lake) : t;
}

namespace {

// One cell's cloud (cells_at()), all of it that does not depend on the sample. Each cloud's life: its own clock, a cycle
// each cloud lifetime (State::evolve counts lifetimes) give or take a fifth, offset per cell. Each cycle draws a new cloud
// from the cell. It grows (wider, then taller as its thermals rise), lives, then dissolves from the edges in: fair-weather
// cumulus last some 10 to 40 minutes (Plank 1969). Frozen, every cloud is in mid life.
void draw_cell(const State &p_state, int p_cx, int p_cz, CellCloud &r_cell) {
	r_cell.age = 0.5f;
	r_cell.sx = p_cx;
	r_cell.sz = p_cz;
	if (p_state.evolve >= 0.0f) {
		const float ph = p_state.evolve * Math::lerp(0.8f, 1.25f, hash2(p_cx + 911, p_cz - 37)) + hash2(p_cx - 511, p_cz + 263);
		const float kc = Math::floor(ph);
		r_cell.age = ph - kc;
		r_cell.sx = p_cx + 7349 * int(kc);
		r_cell.sz = p_cz - 3203 * int(kc);
	}
	r_cell.draw = hash2(r_cell.sx + 7919, r_cell.sz - 4241);
}

Vector2 cell_middle(const State &p_state, int p_cx, int p_cz) {
	return (Vector2(p_cx, p_cz) + Vector2(0.5f, 0.5f)) * p_state.cell_size + p_state.drift;
}

// How many cells hold a cloud at the cell's middle, for sparse skies.
float cell_present(const State &p_state, int p_cx, int p_cz) {
	return float(cover_type_at(p_state, cell_middle(p_state, p_cx, p_cz)).x) * (p_state.evolve >= 0.0f ? 2.9f : 2.2f);
}

void shape_cell(const State &p_state, int p_cx, int p_cz, CellCloud &r_cell) {
	const int sx = r_cell.sx;
	const int sz = r_cell.sz;
	r_cell.centre = Vector2(float(p_cx) + 0.15f + 0.7f * hash2(sx, sz + 3571), float(p_cz) + 0.15f + 0.7f * hash2(sx - 2713, sz));
	const float size = Math::pow(hash2(sx + 1237, sz + 9109), 1.8f);
	r_cell.width = 0.2f + 0.55f * size;
	r_cell.width_grown = Math::lerp(0.7f, 1.0f, smoothstep(0.0f, 0.2f, r_cell.age));
}

// The cloud's type read at its middle (wc_cells in the shader): read at each sample, a cloud near a storm or a
// ridge cumulus took a different height across it, cut into walls and flat slabs where the type fell off.
// Its base read at its middle too: a ridge cumulus or a storm sets its own base (kilometres over the map's
// on a high crest), and a cloud straddling that step was sheared into a wall and a slab.
void raise_cell(const State &p_state, int p_cx, int p_cz, CellCloud &r_cell) {
	const Vector2 cc = cell_middle(p_state, p_cx, p_cz);
	r_cell.type = type_at(p_state, cc, 0.0f);
	r_cell.top = top_height(p_state, r_cell.type);
	r_cell.base = p_state.storm_count > 0 ? base_at(p_state, cc) : 0.0f; // Without storms the sample's own.
}

void crown_cell(CellCloud &r_cell) {
	const int sx = r_cell.sx;
	const int sz = r_cell.sz;
	r_cell.height_grown = Math::lerp(0.3f, 1.0f, smoothstep(0.0f, 0.3f, r_cell.age)) * 2.0f;
	r_cell.height_draw = Math::lerp(0.75f, 1.25f, hash2(sx + 5, sz + 11));
	r_cell.sag = Math::lerp(0.4f, 1.0f, hash2(sx + 71, sz - 19));
	r_cell.born = smoothstep(0.0f, 0.08f, r_cell.age);
	r_cell.gone = 1.2f * smoothstep(0.75f, 1.0f, r_cell.age);
	for (int b = 0; b < 3; b++) {
		const float a = float(Math::TAU) * hash2(sx + 31 * b, sz + 577);
		r_cell.bubble_dir[b] = Vector2(Math::cos(a), Math::sin(a));
		r_cell.bubble_off[b] = 0.3f * hash2(sx - 97 * b, sz + 1499);
		r_cell.bubble_width[b] = 0.45f + 0.15f * hash2(sx + 401 * b, sz - 733);
		r_cell.bubble_height[b] = Math::lerp(0.5f, 0.75f, hash2(sx - 61 * b, sz - 3331));
	}
}

bool cells_vary(const State &p_state) {
	return p_state.storm_count > 0 || p_state.lake_params.x > 0.0f;
}

} // namespace

void CellTable::build(const State &p_state, const Vector2 *p_points, int p_count) {
	size = Vector2i();
	cells.clear();
	Vector2 lo;
	Vector2 hi;
	for (int i = 0; i < p_count; i++) {
		const Vector2 q = (wind_stretch(p_state, p_points[i]) - p_state.drift) / p_state.cell_size;
		lo = i == 0 ? q : lo.min(q);
		hi = i == 0 ? q : hi.max(q);
	}
	if (p_count == 0 || (hi.x - lo.x + 4.0f) * (hi.y - lo.y + 4.0f) > float(MAX_CELLS)) {
		return; // Under a very low sun: cells_at() draws them as it goes.
	}
	corner = Vector2i(int(Math::floor(lo.x)) - 1, int(Math::floor(lo.y)) - 1); // The neighbours a sample looks at.
	size = Vector2i(int(Math::floor(hi.x)) + 2, int(Math::floor(hi.y)) + 2) - corner;
	cells.resize(size.x * size.y);
	const bool varied = cells_vary(p_state);
	for (int z = 0; z < size.y; z++) {
		for (int x = 0; x < size.x; x++) {
			const int cx = corner.x + x;
			const int cz = corner.y + z;
			CellCloud &c = cells[z * size.x + x];
			draw_cell(p_state, cx, cz, c);
			c.present = cell_present(p_state, cx, cz);
			shape_cell(p_state, cx, cz, c);
			if (varied) {
				raise_cell(p_state, cx, cz, c);
			}
			crown_cell(c);
		}
	}
}

float cells_at(const State &p_state, const Vector3 &p_pos, float p_base, Vector2 p_ct, float p_warp) {
	const float cell = p_state.cell_size;
	const Vector2 q = (wind_stretch(p_state, Vector2(p_pos.x, p_pos.z)) - p_state.drift) / cell;
	const int gx = int(Math::floor(q.x));
	const int gz = int(Math::floor(q.y));
	const float top = top_height(p_state, p_ct.y);
	// More cells hold a cloud while they come and go: a cloud spends about a quarter of its life growing or dissolving.
	const float present = p_ct.x * (p_state.evolve >= 0.0f ? 2.9f : 2.2f);
	const float grow = Math::lerp(1.0f, 1.3f, smoothstep(0.3f, 0.7f, p_ct.x));
	const bool varied = cells_vary(p_state);
	const float own_height = varied ? 0.0f : Math::lerp(0.3f, 1.1f, smoothstep(0.2f, 0.9f, p_ct.y));
	const float lowc = 1.0f - smoothstep(0.2f, 0.3f, p_ct.x);
	// A bake's cells are drawn once (CellTable); any other sample draws its own, as far as it needs them.
	const CellTable *table = p_state.cell_table;
	CellCloud drawn;
	float best = 0.0f;
	for (int j = -1; j <= 1; j++) {
		for (int i = -1; i <= 1; i++) {
			const int cx = gx + i;
			const int cz = gz + j;
			const CellCloud *known = table ? table->find(cx, cz) : nullptr;
			if (!known) {
				draw_cell(p_state, cx, cz, drawn);
			}
			const CellCloud &c = known ? *known : drawn;
			// Present where the cover here beats the cell's draw, fading over a margin: the cover is read at the sample,
			// so a hard test cut a cloud off by a wall where it crossed a change in cover; now it shrinks toward it.
			// In a sparse sky (cover under 0.3) the cover is read at the cell's middle instead: one value for the whole
			// cloud. Read at each sample, the cloud took the cover noise's own outline where it crossed the draw, and
			// value noise thresholded is blocky (square clouds at low cover).
			const float draw = c.draw;
			float pres = present;
			if (lowc > 0.0f && present > draw - 0.15f) {
				pres = Math::lerp(present, known ? c.present : cell_present(p_state, cx, cz), lowc);
			}
			const float keep = CLAMP((pres - draw) * 4.0f, 0.0f, 1.0f);
			if (keep <= 0.0f) {
				continue;
			}
			if (!known) {
				shape_cell(p_state, cx, cz, drawn);
			}
			const Vector2 centre = c.centre;
			const float r = MIN(c.width * grow, 0.95f) * Math::lerp(0.6f, 1.0f, keep) * c.width_grown;
			const float u = (q - centre).length() / r;
			if (u >= 1.0f) {
				continue;
			}
			if (!known) {
				if (varied) {
					raise_cell(p_state, cx, cz, drawn);
				}
				crown_cell(drawn);
			}
			const float top_c = varied ? c.top : top;
			const float bc = p_state.storm_count > 0 ? c.base : p_base;
			const float type_height = varied ? Math::lerp(0.3f, 1.1f, smoothstep(0.2f, 0.9f, c.type)) : own_height;
			// Height from width: humilis about half as tall as wide, mediocris nearly as tall, congestus taller.
			const float hgt = MIN(top_c, c.height_grown * r * cell * type_height * c.height_draw);
			// The base sags under the cloud's middle: the updraft core carries moister air, so it condenses a little
			// lower than the cloud's edges (bases are level to tens of metres over a field, lowest under the strongest
			// updrafts; Stull, Practical Meteorology 2017, ch. 6), up to 5% of the cloud's height and BASE_SAG.
			const float sag = MIN(0.05f * hgt, BASE_SAG) * c.sag * (1.0f - u * u) / hgt;
			const float hh = (p_pos.y - bc) / hgt * (1.0f / (1.0f + sag)) + sag / (1.0f + sag);
			if (hh <= 0.0f || hh >= 1.0f) {
				continue;
			}
			// The body: straight-sided up to half its height, a little narrower at the base.
			const float k = (hh - 0.45f) / 0.55f;
			float rr = hh < 0.45f ? 1.0f : Math::sqrt(MAX(1.0f - k * k, 0.0f));
			rr *= Math::lerp(0.85f, 1.0f, smoothstep(0.0f, 0.12f, hh));
			float env = (rr - u * p_warp) / 0.6f;
			// Thermal bubbles on top (Neyret 1997's hierarchical bubbles): three domes, each a spheroid half to two
			// thirds the cloud's width, off its axis (all within its cell) and at their own heights, so the top rises in rounded turrets
			// of different heights, the cauliflower crest, not one smooth cap.
			for (int b = 0; b < 3; b++) {
				const Vector2 cb = centre + c.bubble_dir[b] * (c.bubble_off[b] * r);
				const float rb = r * c.bubble_width[b];
				const float yb = c.bubble_height[b];
				const float vb = 0.3f * rb / r + 0.1f;
				const Vector2 dq = (q - cb) / rb;
				const float dy = (hh - yb) / vb;
				const float d = Math::sqrt(dq.length_squared() + dy * dy);
				env = MAX(env, (1.0f - d * p_warp) / 0.6f);
			}
			// Born thin, then dissolving: the outline shrinks into the noise from the edges in.
			// Where the cover thins past the cell's draw the cloud thins (keep scales its density) rather than its
			// radius: a radius following the cover read at each sample collapsed across a cover gradient into straight
			// cut walls (a boxy cloud at low cover).
			env = (env * c.born - c.gone) * keep;
			// The base's softness in the cloud's own height (its sagged base), not the column's: a flat cut at the
			// column's base would shave the sag off.
			env *= smoothstep(0.0f, 0.07f, hh);
			best = MAX(best, CLAMP(env, 0.0f, 1.0f));
		}
	}
	return best;
}

// Density effectors (State::effectors; wc_effector in the shader): each a sphere whose strength falls off linearly
// to its edge (as Sunshine Clouds 2's point effectors, Bonkahe 2025), summed. A positive one widens the cloud
// envelope there, so the shape noise carves a cloud round it (a fire's plume feeding a cumulus, its pyrocumulus);
// a negative one scales the density down (a blast clearing a hole). Clamped to -1..1.
float effector_at(const State &p_state, const Vector3 &p_pos) {
	float e = 0.0f;
	for (int i = 0; i < p_state.effector_count; i++) {
		const float *f = p_state.effectors[i];
		const float d = Vector3(f[0], f[1], f[2]).distance_to(p_pos);
		if (d < f[3]) {
			e += f[4] * (1.0f - d / f[3]);
		}
	}
	return CLAMP(e, -1.0f, 1.0f);
}

// Wave clouds (lenticulars). Air carried up a mountain wave by eta metres cools at the dry rate (9.8 K/km) and
// its dew point at 1.8 K/km, so it saturates once eta passes 125 m per kelvin of dew point depression (Wallace and
// Hobbs 2006, 3.5); past that it condenses at the moist adiabat's rate, about 2 g/kg a kilometre near 0 C,
// falling with temperature (Clausius-Clapeyron, 6% a kelvin). Optical extinction from the condensed water,
// 1.5 LWC / (rho r_e) with droplets of 10 um, ice of 30 um below -25 C (Stephens 1978). The humidity aloft is the
// air round about (Manabe and Wetherald's profile), moistened where the mid or high layer has cover:
// saturated in its clouds and moist round them (wave_layer_rh()). Within a moist layer the humidity varies in thin sheets (a few hundred
// metres; the radiosonde's stepped profiles), which stacks the lens into plates (pile d'assiettes).
// The air round about (not a lifted parcel): Manabe and Wetherald's (1967) relative humidity profile,
// RH = RH0 (p / p0 - 0.02) / 0.98 (pressure with an 8 km scale height), the temperature at the model's 6.5 K/km;
// the free troposphere is drier than the ground air, so only the moist layers make wave cloud.
static float wave_env_depression(float p_t0, float p_rh0, float p_dz) {
	const float t = p_t0 - 0.0065f * p_dz;
	const float q = Math::exp(-MAX(p_dz, 0.0f) / 8000.0f);
	const float rh = CLAMP(p_rh0 * (q - 0.02f) / 0.98f, 0.01f, 1.0f);
	const float tk = t + 273.15f;
	return -Math::log(rh) * tk * tk / 5423.0f;
}

// A moist layer's relative humidity in its clear air: saturated in its clouds, 0.93 at their edges, falling to
// 0.68 half a cover's width of noise outside them (a moist layer is moist round its clouds as
// well, which is where the waves raise lenses without other cloud), and no lower than 0.8 once the layer's cover
// is 0.3 or more: such a layer runs moist for tens of kilometres between its cloudlets (soundings on wave days show
// 70 to 90 % aloft), so a strong wave (350 m of lift and up) condenses lenses anywhere along it, not only under a
// patch of altocumulus. Without the floor a lee wave over a dry gap in the patches made almost no cloud.
static float wave_layer_rh(float p_noise, float p_cover, float p_c) {
	const float u = (p_noise - (1.0f - p_cover)) / MAX(p_cover, 0.001f);
	float rh = CLAMP(0.93f + 0.5f * u, Math::lerp(0.5f, 0.8f, smoothstep(0.1f, 0.3f, p_cover)), 0.93f);
	if (p_c > 0.001f) {
		rh = MAX(rh, 1.0f - 0.03f * (1.0f - p_c));
	}
	return rh;
}

static float wave_rh_depression(float p_rh, float p_tk) {
	return -Math::log(MAX(p_rh, 0.01f)) * p_tk * p_tk / 5423.0f;
}

float wave_dew_depression_at(const State &p_state, const Vector3 &p_pos) {
	const float dz = p_pos.y - p_state.air_y0;
	const float tk = p_state.air_t0 - 0.0065f * dz + 273.15f;
	float dep = wave_env_depression(p_state.air_t0, p_state.air_rh0, dz);
	const Vector2 xz(p_pos.x, p_pos.z);
	if (p_state.mid_cover > 0.001f) {
		// The layer's moisture for lenses at three times the altocumulus patches' scale, without their saturated cores:
		// read at the patches' own scale the lift condensed only inside patches, and each lens's outline was a patch's
		// (an irregular blob seen from below). Broad and smooth, the moisture leaves the outline to the wave's crest:
		// long, smooth lenses along it, as observed.
		const float n = cover_noise(xz + Vector2(4721.0f, 8363.0f), p_state.mid_drift, 3.0f * p_state.mid_scale, p_state.evolve);
		const float rh = wave_layer_rh(n, p_state.mid_cover, 0.0f);
		// A flat-topped profile (exp(-d^4)): moist through some 800 m with sharp edges, as a sounding's moist layer under
		// an inversion; a Gaussian's long tails let a strong wave condense a lens 1.5 km deep (a blob, not a lens).
		const float d = (p_pos.y - p_state.mid_height) / (0.75f * p_state.mid_thickness + 150.0f);
		const float w = Math::exp(-d * d * d * d) * MIN(1.0f, 4.0f * p_state.mid_cover);
		dep = Math::lerp(dep, MIN(dep, wave_rh_depression(rh, tk)), w);
	}
	if (p_state.high_cover > 0.001f) {
		const float n = cover_noise(xz + Vector2(9137.0f, 3301.0f), p_state.high_drift, p_state.high_scale, p_state.evolve);
		const float rh = wave_layer_rh(n, p_state.high_cover, high_cover_at(p_state, xz));
		const float d = (p_pos.y - p_state.high_height) / 800.0f;
		const float w = Math::exp(-d * d) * MIN(1.0f, 4.0f * p_state.high_cover);
		dep = Math::lerp(dep, MIN(dep, wave_rh_depression(rh, tk)), w);
	}
	return dep + wave_plate_depression(p_state, p_pos);
}

// Pile of plates (altocumulus lenticularis duplicatus, "pile d'assiettes"): where the moist layer is stratified in
// thin sheets (the radiosonde's stepped humidity), moister and drier sheets alternate about 220 m apart (a lens is 200 to 800 m deep): the moist
// ones 0.8 K nearer saturation, the dry ones 5 K further (625 m more lift), so the dry sheets stay clear as gaps between
// plates unless the wave is very strong (a 1.6 K swing only embossed grooves into one thick lens), so each lens's edge splits into plates of different widths stacked one over
// another, merging where the lift is largest (WMO International Cloud Atlas, Ac len duplicatus). In patches some
// 10 km across; the sheets keep their heights over neighbouring lenses (moist layers run for tens of km), tilting a
// little over 15 km and undulating some 150 m over 3 km (a lens's dome cut by level sheets drew each plate's edge as a
// perfect ellipse, read as a ghost disc from below). Added per sample (the sky's march reads the rest of the depression once a coarse step).
float wave_plate_depression(const State &p_state, const Vector3 &p_pos) {
	if (p_state.mid_cover <= 0.001f) {
		return 0.0f;
	}
	const Vector2 xz(p_pos.x, p_pos.z);
	const float stack = smoothstep(0.05f, 0.35f, value_noise(xz / 9000.0f + Vector2(3.1f, 7.7f)));
	if (stack <= 0.0f) {
		return 0.0f;
	}
	const float d = (p_pos.y - p_state.mid_height) / (0.75f * p_state.mid_thickness + 150.0f);
	const float sheets = 0.5f + 0.5f * Math::sin(float(Math::TAU) * ((p_pos.y - p_state.mid_height) / 220.0f + 0.15f * value_noise(xz / 15000.0f) + 0.7f * value_noise(xz / 3000.0f + Vector2(8.3f, 2.9f))));
	return stack * Math::exp(-d * d) * Math::lerp(-0.8f, 5.0f, smoothstep(0.35f, 0.65f, sheets));
}

float wave_extinction_at(const State &p_state, const Vector3 &p_pos) {
	const bool in_a = p_state.wave_y1 > p_state.wave_y0 && p_pos.y >= p_state.wave_y0 && p_pos.y <= p_state.wave_y1;
	const bool in_b = p_state.wave_y3 > p_state.wave_y2 && p_pos.y >= p_state.wave_y2 && p_pos.y <= p_state.wave_y3;
	if (!in_a && !in_b) {
		return 0.0f;
	}
	const float eta = mountain_wave_eta(p_state.wave_eta, p_state.wave_n, p_state.wave_corner, p_state.wave_size, p_state.wave_levels, p_pos);
	if (eta <= 0.0f) {
		return 0.0f;
	}
	// wave_dew_depression_at() adds the plates' sheets; their dry gaps close where the lift is large (wc_plate_x()).
	// The moisture the air brought from upstream: read at the height it came from, p - eta (Long's model: streamlines
	// carry their upstream properties, z0 = z - delta). Read at the point itself, the moist layer stood still while the
	// wave lifted the air through it, so a lens saturated level by level and thickened slowly from its outline (a
	// translucent taper a kilometre wide from below). Carried with the air, the whole layer between its bounding
	// streamlines saturates together where the lift first exceeds its deficit: the lens is its full depth within metres
	// of its edge, with a crisp rim, and its top and bottom follow the streamlines.
	const Vector3 origin(p_pos.x, p_pos.y - eta, p_pos.z);
	const float pd = wave_plate_depression(p_state, origin);
	const float x0 = eta - 125.0f * (wave_dew_depression_at(p_state, origin) - pd);
	const float x = x0 - 125.0f * (pd > 0.0f ? pd * (1.0f - smoothstep(900.0f, 2000.0f, x0)) : pd);
	if (x <= 0.0f) {
		return 0.0f;
	}
	const float tc = p_state.air_t0 - 0.0065f * (p_pos.y - p_state.air_y0) - 0.0098f * eta;
	const float rate = 2.0e-6f * Math::exp(0.06f * MAX(tc, -40.0f)); // kg/kg a metre of lift
	const float rho_air = 1.225f * Math::exp(-p_pos.y / 8500.0f);
	const float water = rho_air * rate * x; // kg/m^3
	const float ice = CLAMP((-20.0f - tc) / 10.0f, 0.0f, 1.0f);
	// Adiabatic droplets (as wc_wave_sigma()): the drops condense on a fixed number of nuclei, 150 per cm^3 (wave clouds
	// carry 100 to 300, Heymsfield and Miloshevich 1993), so their radius is the cube root of the water over that number.
	const float r_liq = CLAMP(Math::pow(water / (4188.8f * 1.5e8f), 1.0f / 3.0f), 1.0e-6f, 20.0e-6f);
	return 1.5f * water / Math::lerp(1000.0f * r_liq, 917.0f * 30e-6f, ice);
}

Vector4 wave_slab(const State &p_state, const float *p_eta_max) {
	const float split = 0.5f * (p_state.mid_height + p_state.high_height);
	float y0 = 1.0e9f;
	float y1 = -1.0e9f;
	float y2 = 1.0e9f;
	float y3 = -1.0e9f;
	for (float y = 1000.0f; y <= 10000.0f; y += 250.0f) {
		// The largest lift at this height (linear between the levels, as mountain_wave_eta()).
		float e;
		const float *lv = p_state.wave_levels;
		if (y <= lv[0]) {
			e = p_eta_max[0];
		} else if (y >= lv[3]) {
			e = p_eta_max[3];
		} else {
			int k = 0;
			while (k < 2 && y > lv[k + 1]) {
				k++;
			}
			e = Math::lerp(p_eta_max[k], p_eta_max[k + 1], (y - lv[k]) / (lv[k + 1] - lv[k]));
		}
		if (e <= 0.0f) {
			continue;
		}
		// The moistest the air there can be now: each layer at its fullest local cover.
		const State &s = p_state;
		const float dz = y - s.air_y0;
		const float tk = s.air_t0 - 0.0065f * dz + 273.15f;
		float dep = wave_env_depression(s.air_t0, s.air_rh0, dz);
		if (s.mid_cover > 0.001f) {
			const float d = (y - s.mid_height) / (1.5f * s.mid_thickness + 300.0f);
			dep = Math::lerp(dep, MIN(dep, wave_rh_depression(0.93f, tk)), Math::exp(-d * d) * MIN(1.0f, 4.0f * s.mid_cover));
		}
		if (s.high_cover > 0.001f) {
			const float d = (y - s.high_height) / 800.0f;
			dep = Math::lerp(dep, MIN(dep, wave_rh_depression(0.93f, tk)), Math::exp(-d * d) * MIN(1.0f, 4.0f * s.high_cover));
		}
		if (e > 125.0f * dep) {
			if (y < split) {
				y0 = MIN(y0, y - 250.0f);
				y1 = MAX(y1, y + 250.0f);
			} else {
				y2 = MIN(y2, y - 250.0f);
				y3 = MAX(y3, y + 250.0f);
			}
		}
	}
	return Vector4(y0, MIN(y1, split), MAX(y2, split), y3);
}

// Stratocumulus: a deck broken into closed cells, each a slow overturning under the inversion whose middle rises
// thick and whose rim sinks thin, 1.5 to 3 km across for a 300 to 500 m deep layer (aspect about 30:1; Wood 2012,
// Mon. Wea. Rev. 140), lined up into rolls along the wind when it mixes the layer (Atkinson and Zhang 1996).
float sc_share(float p_type) {
	return smoothstep(0.06f, 0.14f, p_type) * (1.0f - smoothstep(0.3f, 0.42f, p_type));
}

// Layered cloud (stratus, stratocumulus) is one sheet from the deck's noise, not single clouds: broken stratocumulus
// at half cover is flat patches of the sheet, not puffs (WMO International Cloud Atlas: Sc "in patches, sheet or
// layer", St "a generally grey cloud layer with a fairly uniform base"). So the single clouds give way to the sheet
// below type 0.36, and the sheet reaches down to a broken sky.
float layered_share(float p_type) {
	return 1.0f - smoothstep(0.22f, 0.36f, p_type);
}

float sc_cells_at(const State &p_state, Vector2 p_xz) {
	const Vector2 q0 = p_xz - p_state.drift;
	const Vector2 d = p_state.sc_dir;
	Vector2 q(q0.dot(d) / (p_state.sc_cell * p_state.sc_roll), (q0.x * -d.y + q0.y * d.x) / p_state.sc_cell);
	// Warped a third of a cell: the cells' borders (Voronoi edges) are straight lines, and a sparse sky of heaps came
	// out as polygons with straight sides.
	q += 0.35f * (Vector2(value_noise(q * 1.7f + Vector2(3.1f, 5.7f)), value_noise(q * 1.7f + Vector2(8.3f, 1.9f))) - Vector2(0.5f, 0.5f));
	const int gx = int(Math::floor(q.x));
	const int gz = int(Math::floor(q.y));
	float f1 = 9.0f;
	float f2 = 9.0f;
	for (int j = -1; j <= 1; j++) {
		for (int i = -1; i <= 1; i++) {
			const Vector2 c(float(gx + i) + hash2(gx + i + 4057, gz + j - 911), float(gz + j) + hash2(gx + i - 6311, gz + j + 2207));
			const float dist = (q - c).length();
			if (dist < f1) {
				f2 = f1;
				f1 = dist;
			} else if (dist < f2) {
				f2 = dist;
			}
		}
	}
	return smoothstep(0.0f, 0.7f, f2 - f1);
}

// A storm's cumulonimbus: one body, not a field of single cumulus (cells_at makes clouds of a kilometre or two).
// Built as an envelope with a hard edge, as Nubis shapes a storm (Schneider and Vos 2015: the base shape times the
// height signal, high-frequency erosion only at the edge, so the mass reads as one isosurface; Schneider 2022,
// "The Real-Time Volumetric Superstorms of Horizon Forbidden West": dense, hard-edged storm volumes), with the
// structure a cumulonimbus shows (Houze 1993, Cloud Dynamics, 8; WMO International Cloud Atlas, Cb incus):
// - the tower: about 1.6 core radii across, leaning downwind with height, its wall pushed in and out by the shape
//   noise (the cauliflower turrets; the detail erosion then billows its skin), up to the anvil's base, with an
//   overshooting dome over its axis to the storm's top;
// - the anvil: a flat, thin ice sheet under the tropopause (its top at 97% of the storm's height), spreading
//   downwind along the wind aloft as a fan (1 core radius each side at the tower, widening 0.35 per radius out, to
//   7 radii), a sharp edge upwind and a frayed one downwind, thick over the tower (17% of the height) and thinning
//   to 7% far out, its underside a flat ceiling;
// - mammatus: under the anvil's overhang (away from the tower), where the air below is dry (sublimation drives
//   them; Schultz et al. 2006), the underside sags into lobes up to 500 m deep, 1 to 2 km across on a jittered
//   grid.
// Returns the envelope (0 to 1; the anvil's ice at 0.55 of the tower's density); r_near: the clear zone round the
// tower where single cells fade (the updraft's subsidence).
float mammatus_depth(Vector2 p_xz, Vector2 p_drift) {
	const Vector2 q = (p_xz - p_drift) / 1600.0f;
	const int gx = int(Math::floor(q.x));
	const int gz = int(Math::floor(q.y));
	float dep = 0.0f;
	for (int j = -1; j <= 1; j++) {
		for (int i = -1; i <= 1; i++) {
			const int cx = gx + i;
			const int cz = gz + j;
			const Vector2 cp(float(cx) + hash2(cx + 811, cz - 3373), float(cz) + hash2(cx - 2939, cz + 617));
			const float h = hash2(cx + 4127, cz + 9133);
			const float h2 = hash2(cx - 6143, cz + 2207);
			// Sizes and depths vary cell to cell (0.45 to 0.85 of the grid across, 0.25 to 1 deep) and a fifth of the
			// cells hold none, so no row of identical puffs repeats.
			if (h2 < 0.2f) {
				continue;
			}
			const float r = (q - cp).length() / (0.45f + 0.4f * h);
			// A rounded bell, not a hemisphere: a hemisphere met the sheet at a right angle and read as a flat disc with
			// a sharp rim (a crater) from below; the bell curves smoothly out of the sheet into a hanging pouch.
			const float bell = MAX(1.0f - r * r, 0.0f);
			dep = MAX(dep, (0.25f + 0.75f * h2) * bell * Math::sqrt(bell));
		}
	}
	// In patches about 6 km across: mammatus come in fields with smooth stretches between.
	return 900.0f * dep * smoothstep(0.3f, 0.65f, value_noise(q * 0.27f + Vector2(17.3f, 5.1f)));
}

// A storm's tower (wc_storm_tower in the shader): a core column and eight rising bubbles, each a thermal 0.7 to 1.4
// core radii across set round the axis at its own height and bearing, larger higher up, and a crown. A cumulonimbus
// is a few huge rounded towers, each lit on its sun side and grey on its shadow side (the shading comes from the
// bubbles' own shape); outlines from noise alone came out as an even mottle over a cylinder. Offsets in metres from
// the leaned axis; returns 0 to 1.
static float storm_tower(const Vector2 &p_d, float p_y, float p_r, float p_h, float p_noise, int p_seed) {
	const float hh = p_y / p_h;
	const float jitter = 0.15f * (p_noise - 0.45f);
	// Tapering and lumpy (WMO Cloud Atlas, cumulonimbus): the updraft is broadest low down and narrows toward the
	// top, where it spreads into the anvil instead; its radius wanders round the axis and up it (three low
	// harmonics), so no stretch of wall is a straight cylinder. Widening upward it stood as a built column.
	const float th0 = p_d.length_squared() > 1.0f ? Math::atan2(p_d.y, p_d.x) : 0.0f;
	const float sd = p_seed * 2.3f;
	const float lump = 0.14f * Math::sin(3.0f * th0 + 4.0f * hh + sd) + 0.09f * Math::sin(5.0f * th0 - 7.0f * hh + 1.7f * sd) + 0.06f * Math::sin(2.0f * th0 + 11.0f * hh - sd);
	// Domed over its top (a congestus' rounded head; the main tower's is under its anvil).
	const float rc = Math::lerp(0.95f, 0.68f, smoothstep(0.05f, 1.0f, hh)) * (1.0f + lump) * Math::sqrt(1.0f - 0.85f * smoothstep(0.65f, 1.0f, hh));
	// Blended as metaballs (Wyvill et al. 1986): each part's field (1 - (0.7 x)^2)^2, summed, the outline where the
	// sum is a quarter (each part's own radius alone), so the turrets fuse into the wall with fillets (cauliflower);
	// the max of hard-edged spheres read as balls stuck on a column.
	const float x0 = p_d.length() / (p_r * rc) - jitter;
	const float c0 = MAX(1.0f - 0.49f * x0 * x0, 0.0f);
	float f = c0 * c0;
	// Sixteen turrets set on the wall (most of each outside it), smaller higher up, so the outline is a stack of
	// cauliflower crests; the last is the overshooting top, over the axis.
	for (int k = 0; k < 17; k++) {
		const int hk_seed = p_seed * 17 + k;
		const float hk = k < 16 ? 0.06f + 0.052f * k : 0.86f;
		float rk = k < 16 ? (0.26f + 0.16f * hash2(hk_seed, 3301)) * Math::lerp(1.0f, 0.75f, hk) : 0.42f;
		rk = MIN(rk, (0.99f - hk) * p_h / p_r); // under the column's top
		// Out of reach in height its field is zero (past 1 / 0.7 of its radius): skipped before its bearing and trig.
		if (Math::abs(p_y - hk * p_h) / (p_r * rk) - jitter >= 1.43f) {
			continue;
		}
		const float th = Math::TAU * hash2(hk_seed, 7919);
		const float lk = 0.14f * Math::sin(3.0f * th + 4.0f * hk + sd) + 0.09f * Math::sin(5.0f * th - 7.0f * hk + 1.7f * sd) + 0.06f * Math::sin(2.0f * th + 11.0f * hk - sd);
		const float o = k < 16 ? Math::lerp(0.95f, 0.68f, smoothstep(0.05f, 1.0f, hk)) * (1.0f + lk) * (0.72f + 0.2f * hash2(hk_seed, 104729)) : 0.1f;
		const Vector3 q(p_d.x / p_r - o * Math::cos(th), (p_y - hk * p_h) / p_r, p_d.y / p_r - o * Math::sin(th));
		const float xk = q.length() / rk - jitter;
		const float ck = MAX(1.0f - 0.49f * xk * xk, 0.0f);
		f += ck * ck;
	}
	return smoothstep(0.18f, 0.32f, f);
}

// The flanking line's direction (wc_storm_flank_dir in the shader): a line of towers stepping down from the main
// updraft along the storm's rear flank, across its motion and a little behind it (WMO Cloud Atlas; Doswell 2001).
static Vector2 storm_flank_dir(const State &p_state) {
	const Vector2 m = p_state.storm_dir;
	return (m * -0.55f + Vector2(-m.y, m.x)).normalized();
}

float storm_body_at(const State &p_state, const Vector3 &p_pos, float p_base, float p_noise, float *r_near, float *r_thin) {
	float best = 0.0f;
	float thin = 1.0f;
	float near = 0.0f;
	const Vector2 xz(p_pos.x, p_pos.z);
	const Vector2 dir = p_state.high_dir;
	for (int i = 0; i < p_state.storm_count; i++) {
		const float *s = p_state.storms[i];
		// Deep convection only (State::storm_deep): a ridge cumulus is a cumulus, not a tower with an anvil.
		const float g = s[3] * p_state.storm_deep[i];
		if (g <= 0.01f) {
			continue;
		}
		// Shallower in cold air: a winter storm (thundersnow, lake-effect convection) tops out at 3 to 5 km against a
		// summer cumulonimbus' 10 to 15 (Market et al. 2002; Niziol et al. 1995), the cold air holding less water and
		// its tropopause lower: from 45% of the full height at -10 C to all of it at 20 C.
		const float cold = Math::lerp(0.45f, 1.0f, smoothstep(-10.0f, 20.0f, p_state.air_t0));
		const float hgt = top_height(p_state, 1.0f) * g * cold;
		// The body's radius: the storm's core radius (its rain and outflow), but no less than 0.3 of its height. A
		// mature cumulonimbus is about as wide as it is tall (5 to 15 km; Houze 2014, ch. 8); a small core under a full
		// 12 km column stood as a thin stem under a round cap, a mushroom cloud.
		const float r = MAX(s[2], 0.3f * hgt);
		const Vector2 d = xz - Vector2(s[0], s[1]);
		const float a = d.dot(dir) / r;
		const float c = (d.x * -dir.y + d.y * dir.x) / r;
		// The tower.
		const float hh = (p_pos.y - p_base) / hgt;
		const float ax = (d - dir * (r * 0.3f * hh * hh)).length() / r;
		// The single cells give way over the whole updraft region and its inflow (about three radii), so the tower
		// stands alone above its flanking cloud instead of hidden in a crowd of congestus as tall as itself.
		near = MAX(near, (1.0f - smoothstep(2.6f, 3.8f, ax)) * g);
		float e = 0.0f;
		float k = 1.0f;
		if (hh > 0.0f && hh < 1.0f && ax < 2.4f) {
			// Hard outlines (the last fifth of each bubble): a wide soft rim let the erosion bore through into foam.
			e = storm_tower(d - dir * (r * 0.3f * hh * hh), p_pos.y - p_base, r, hgt, p_noise, i);
		}
		// The flanking line: three towers stepping down from the main one, each lower and narrower.
		for (int j = 0; j < 3; j++) {
			const float hj = hgt * (0.55f - 0.15f * j);
			const float rj = r * (0.42f - 0.075f * j);
			const Vector2 dj = d - storm_flank_dir(p_state) * (r * (1.15f + 0.7f * j));
			// Gated at the tower's full reach (its widest turret's offset and radius, about 1.9 of its own): at 1.3 the
			// gate cut its outer turrets off flat.
			if (p_pos.y > p_base && p_pos.y < p_base + hj && dj.length_squared() < 3.61f * rj * rj) {
				e = MAX(e, storm_tower(dj, p_pos.y - p_base, rj, hj, p_noise, 8 + 3 * i + j) * g);
			}
		}
		// The anvil: smaller in cold air (a shallow winter storm's outflow spreads less), so it does not shade the
		// whole tower.
		const float a_s = a / cold;
		// The anvil.
		if (a > -2.0f && a_s < 7.5f) {
			const float frac = 0.97f - (0.17f - 0.1f * smoothstep(0.0f, 6.0f, a_s));
			float sag = 0.0f;
			// Fanning out downwind from little wider than the tower's top (a sheared anvil, not a round lid).
			const float w = 1.1f + 0.45f * MAX(a_s + 0.9f, 0.0f);
			// Pouches under the sheet only, not at its thin side edges, where they hung as loose lumps.
			const float overhang = smoothstep(2.0f, 3.0f, ax) * (1.0f - 0.7f * smoothstep(0.6f, 0.95f, p_state.air_rh0)) * (1.0f - smoothstep(0.5f, 0.75f, Math::abs(c) / w));
			if (overhang > 0.0f) {
				sag = mammatus_depth(xz, p_state.high_drift) * overhang * smoothstep(-0.5f, 1.0f, a_s) * (1.0f - smoothstep(4.0f, 6.0f, a_s));
			}
			const float hb = p_base + frac * hgt - sag;
			const float ht = p_base + 0.97f * hgt;
			if (p_pos.y > hb && p_pos.y < ht) {
				// The upwind edge rounded (the overshooting outflow spreads a little against the wind too, a blunt bulge
				// deepest at mid-depth, not a cut wall), roughened by the noise.
				const float hv = (p_pos.y - hb) / MAX(ht - hb, 1.0f);
				const float up_edge = -0.9f - 0.3f * Math::sqrt(MAX(1.0f - (2.0f * hv - 1.0f) * (2.0f * hv - 1.0f), 0.0f)) - 0.25f * (p_noise - 0.5f);
				const float horiz = (1.0f - smoothstep(0.85f, 1.0f, Math::abs(c) / w + 0.3f * (p_noise - 0.5f))) * smoothstep(up_edge - 0.12f, up_edge, a) * (1.0f - smoothstep(5.0f, 7.0f, a_s + 2.0f * (p_noise - 0.5f)));
				const float vert = smoothstep(hb, hb + 30.0f, p_pos.y) * (1.0f - smoothstep(ht - 60.0f, ht, p_pos.y));
				// The anvil is ice: optically about 10 deep over its kilometre or two near the core (extinction near
				// 0.01 per metre) and thinning to 1 or 2 far downwind (Lilly 1988; Garrett 2005), a tenth of the
				// water tower's. Kept as a solid envelope for the erosion, made thin by the density (r_thin).
				const float ea = 0.55f * horiz * vert;
				if (ea > e) {
					e = ea;
					k = 0.15f * (1.0f - 0.7f * smoothstep(1.0f, 6.0f, a_s));
					// The pouches carry the anvil's falling, evaporating precipitation (Schultz et al. 2006): denser than
					// the sheet, so each shades its own lower half and its neighbours, rather than a faint decal.
					// The sheet over them as dense, so seen from afar the underside is one surface with pouches, not
					// separate lumps floating under a faint veil.
					k = MAX(k, 0.25f * overhang * smoothstep(-0.5f, 1.0f, a_s) * (1.0f - smoothstep(4.0f, 6.0f, a_s)));
				}
			}
		}
		if (e > best) {
			best = e;
			thin = k;
		}
	}
	if (r_near) {
		*r_near = near;
	}
	if (r_thin) {
		*r_thin = thin;
	}
	return best;
}

// Cumulus fractus (scud): ragged fragments a few hundred metres under the bases of cumulus and decks in humid air,
// where the moist layer below the condensation level reaches saturation in eddies and the downdrafts' cooled air (WMO
// International Cloud Atlas, fractus and pannus; Houze, Cloud Dynamics 2014, ch. 7). The share of the sky's air
// humid enough: none under 82% at the ground, all by 97%; or rain falling (its evaporation saturates the air under
// the base, pannus under nimbostratus and showers): all by 3 mm/h.
float scud_share(float p_rh, float p_rain) {
	return MAX(smoothstep(0.82f, 0.97f, p_rh), smoothstep(0.3f, 3.0f, p_rain));
}

// The fragments at p under the base b: below a cloud or a deck (its envelope read just above the base), 20 to 450 m
// down, the shape noise at an eighth of its scale thresholded into rags.
float scud_at(const State &p_state, const Vector3 &p_pos, float p_b, Vector2 p_ct, float p_cells_at_base) {
	const float share = p_state.scud;
	const float dz = p_b - p_pos.y;
	if (share <= 0.0f || dz < 20.0f || dz > SCUD_DEPTH) {
		return 0.0f;
	}
	const float under = MAX(smoothstep(0.0f, 0.6f, p_cells_at_base), smoothstep(0.6f, 0.9f, p_ct.x));
	if (under <= 0.0f) {
		return 0.0f;
	}
	const Vector2 dr = p_state.drift;
	const float fn = shape_at(p_state, Vector3(8.0f * (p_pos.x - dr.x) + dr.x, 8.0f * p_pos.y, 8.0f * (p_pos.z - dr.y) + dr.y));
	// The rags' outlines are the noise's, the cloud above only raising it (its footprint as a cut left boxes with
	// straight walls), and their depth wanders with it too.
	const float v = smoothstep(20.0f, 120.0f, dz + 100.0f * (fn - 0.5f)) * (1.0f - smoothstep(150.0f, SCUD_DEPTH, dz + 200.0f * (fn - 0.5f)));
	return 0.5f * share * v * smoothstep(0.45f, 0.8f, fn - 0.2f * (1.0f - under));
}

float extinction_at(const State &p_state, const Vector3 &p_pos) {
	if (p_pos.y < p_state.base_min || p_pos.y > p_state.top_max) {
		return 0.0f;
	}
	const float b = base_at(p_state, Vector2(p_pos.x, p_pos.z));
	// The cells sit on the bases at their middles (cells_at): bounded by the range of those within their reach.
	const Vector2 br = p_state.storm_count > 0 ? base_range(p_state, Vector2(p_pos.x, p_pos.z), b, 3.0f * p_state.cell_size) : Vector2(b, b);
	// A cumulus' sagging base reaches below the condensation level (cells_at), its scud further in humid air.
	if (p_pos.y < br.x - (p_state.scud > 0.0f ? SCUD_DEPTH : BASE_SAG)) {
		return 0.0f;
	}
	// Over the highest cloud the column's surroundings can hold: found before the cover is read, since with a storm on the
	// map most of a bake's samples are up there. Under a storm's anvil the column reaches the storm's height for its body
	// only; the single cells keep their own type's height (wc_extinction_p in the shader), taken at their middles
	// (cells_at), so they are bound by the highest type within their reach, which is no less than the column's own.
	float highest = p_state.type;
	float anvil = 0.0f;
	if (cells_vary(p_state)) {
		highest = type_at(p_state, Vector2(p_pos.x, p_pos.z), 3.0f * p_state.cell_size);
		if (p_state.storm_count > 0) {
			anvil = storm_column_type(p_state, Vector2(p_pos.x, p_pos.z));
			highest = MAX(highest, anvil);
		}
	}
	if (p_pos.y >= br.y + top_height(p_state, highest)) {
		return 0.0f;
	}
	const Vector2 ct = cover_type_at(p_state, Vector2(p_pos.x, p_pos.z));
	const float eff = p_state.effector_count > 0 ? effector_at(p_state, p_pos) : 0.0f;
	// A storm's anvil spreads far past the low cover round its core (several core radii downwind): the cover alone
	// cut it to a round cap over the tower.
	if (ct.x <= 0.001f && eff <= 0.0f && anvil <= 0.0f) {
		return 0.0f;
	}
	const float h = MIN((p_pos.y - b) / top_height(p_state, ct.y), 1.0f);
	const float own = p_pos.y < b + top_height(p_state, ct.y) ? 1.0f : 0.0f;
	const float cu = smoothstep(0.2f, 0.8f, ct.y);
	// Domed tops through the remap, a flat base after it (wc_extinction in the shader).
	// Broken cloud domes over more of its height whatever its type: a narrow band at the top cut the few
	// clouds of a fair sky into flat-topped blocks. Only a deck (high cover) keeps the stratus' flat top.
	const float round_top = Math::lerp(0.6f, Math::lerp(0.15f, 0.6f, cu), smoothstep(0.35f, 0.75f, ct.x));
	const float dome = 1.0f - smoothstep(1.0f - round_top, 1.0f, h);
	const float base = smoothstep(0.0f, Math::lerp(0.2f, 0.03f, cu), h);
	const Vector2 so = shear_offset(p_state, p_pos.y, b);
	const float lay = layered_share(ct.y);
	// The single clouds (cells_at) give way to the sheet where the cloud is all layered.
	const float env = lay < 1.0f ? CLAMP(cells_at(p_state, Vector3(p_pos.x - so.x, p_pos.y, p_pos.z - so.y), b, ct, 1.0f) + 1.5f * MAX(eff, 0.0f), 0.0f, 1.0f) : 0.0f;
	const float deck_cover = smoothstep(Math::lerp(0.55f, 0.15f, lay), Math::lerp(0.85f, 0.45f, lay), ct.x);
	const bool decked = own > 0.0f && base > 0.0f && deck_cover > 0.0f;
	const bool scudded = p_pos.y < b - 20.0f && p_state.scud > 0.0f;
	if (env <= 0.0f && !decked && !scudded && p_state.storm_count == 0) {
		return 0.0f; // Between the clouds: most of a fair sky, before any of the noise is read.
	}
	// Flat bases (wc_extinction_p): the lowest 120 m read the noise at its top, so the outline drops straight to the base.
	const float n = shape_at(p_state, Vector3(p_pos.x - so.x, MAX(p_pos.y, b + 70.0f), p_pos.z - so.y));
	float near_body = 0.0f;
	float thin = 1.0f;
	const float body = p_state.storm_count > 0 ? storm_body_at(p_state, p_pos, b, n, &near_body, &thin) : 0.0f;
	// Nubis's coverage remap, remap(n p, 1 - c, 1, 0, 1): where the noise is high the cloud reaches
	// further up the profile, which domes the tops. Then times the cover (Schneider 2015): the few
	// small clouds of a fair sky are thin and light, where the remap alone made every one as dense as
	// an overcast deck.
	// The single clouds (cells_at), carved by the shape noise into lobes: only their shell, the inside stays whole.
	// A deck (high cover) is the continuous noise's, as before: overcast is one sheet, not cells.
	// The shape noise warps each cloud's outline (its distances stretched by up to half where the noise is low)
	// and carves its shell.
	// The storm's body: solid through, its outline the shape noise's where the envelope falls off.
	const float cells = MAX(n - (1.0f - env), 0.0f) / MAX(env, 0.001f) * (1.0f - lay); // the base's softness is in env (cells_at), each cloud's height its own
	const float sc = sc_share(ct.y);
	// A sheet: its noise lifted so an overcast layer closes (the shape noise alone left gaps at any cover); a
	// stratocumulus deck is then mostly its cells, thick in the middle and thin at the rims.
	// Each cell a rounded heap: its top highest in the middle and lower toward the rim, the outline roughened by
	// the shape noise, so a roll reads as a row of lumpy cells with darker thin gaps between, not one extruded slab.
	float cell = 1.0f;
	if (sc > 0.0f && decked) {
		const float cv = CLAMP(sc_cells_at(p_state, Vector2(p_pos.x, p_pos.z)) + 0.5f * (n - 0.5f), 0.0f, 1.0f);
		const float ht = 0.25f + 0.75f * cv;
		// The base sags under each cell's middle and rises toward its rim (the thick middle reaches lower), so the
		// underside is a row of lumps.
		const float lift = 0.15f * (1.0f - cv);
		cell = Math::lerp(1.0f, (1.0f - smoothstep(0.5f * ht, ht, h)) * smoothstep(lift, lift + 0.08f, h) * (0.5f + 0.7f * cv), sc);
	}
	const float nd = lay > 0.0f ? Math::lerp(n, (0.5f + 0.5f * n) * cell, lay) : n;
	// The cover a ridge cumulus or a shower raises is its cumulus' (cells), not a deck's: read as a deck where it crossed
	// the deck's threshold it drew a dark stratiform slab under the cumulus (cumulus_storm_share).
	const float deck = own * MAX(nd * dome - (1.0f - ct.x), 0.0f) / MAX(ct.x, 0.001f) * base * deck_cover * (1.0f - cumulus_storm_share(p_state, Vector2(p_pos.x, p_pos.z)));
	// Stratocumulus cells dense through their middles (liquid water 0.2 to 0.5 g/m3, extinction about 0.03 to 0.06
	// per metre; Wood 2012) with a soft thin rim: the linear remap left each cell an even, faint disc. Saturating
	// smoothly (3 d / (1 + 2 d): 3 times as steep at the rim, 1 at the full middle) so the depth keeps rising inward,
	// as a cell's optical depth grows with its thickness (tau ~ H^(5/3) in an adiabatic cloud; Brenguier et al.
	// 2000): clamped at a third, every cell was a flat disc inside an even bright ring of one width (backlit, its
	// thin rim alone let the sun through), with a sharp inner edge where the clamp began.
	const float deck_sc = sc > 0.0f ? Math::lerp(deck, 3.0f * deck / (1.0f + 2.0f * deck), sc) : deck;
	// The shelf: a solid wedge from its lowered base to 400 m above the storm's own base, smooth underneath, its
	// upper face roughened by the noise (the lifted inflow condenses all along the front as one cloud).
	float shelf = 0.0f;
	float shelf_top = 0.0f;
	float shelf_arc = 0.0f;
	for (int i = 0; i < p_state.storm_count; i++) {
		const float dr = shelf_drop(p_state, i, Vector2(p_pos.x, p_pos.z));
		if (dr > shelf_top) {
			shelf_top = dr;
			shelf = dr / SHELF_DROP;
			const Vector2 d(p_pos.x - p_state.storms[i][0], p_pos.z - p_state.storms[i][1]);
			shelf_arc = smoothstep(0.45f, 0.85f, d.dot(p_state.storm_dir) / MAX(d.length(), 1.0f));
		}
	}
	// Its top flush with the storm's base (80 m over it), so it hangs from the base as one cloud with it: lowest at the
	// leading edge, rising back into the base under the tower, thinning to a sheet toward the ends of its arc.
	const float wedge_top = shelf_top + 80.0f;
	// Its face in tiers (the lifted inflow condenses in layers): horizontal bands about a quarter of its height, lighter
	// and denser, so the face reads as stepped shelves over a smooth, dark underside.
	const float hn = (p_pos.y - b) / MAX(wedge_top, 1.0f);
	// The top ragged and soft (the noise moves it by 0.3 of the height): flat and sharp, seen side-on it read as a plate.
	const float tiers = Math::lerp(0.55f, 1.0f, smoothstep(0.3f, 0.6f, Math::fmod(hn * 4.0f + 0.15f * n + 4.0f, 1.0f)));
	const float wedge = shelf > 0.0f && hn >= 0.0f ? smoothstep(0.0f, 0.3f, shelf_arc) * smoothstep(0.05f, 0.25f, shelf / MAX(shelf_arc, 0.05f)) * (1.0f - smoothstep(0.55f, 1.0f, hn + 0.3f * (n - 0.5f))) * tiers : 0.0f;
	// The deck gives way there too: the storm's raised cover made a flat-topped sheet round its base (a brim).
	float other = MAX(MAX(cells, deck_sc) * (1.0f - MAX(near_body, shelf)), wedge);
	if (scudded) {
		other = MAX(other, scud_at(p_state, p_pos, b, ct, cells_at(p_state, Vector3(p_pos.x - so.x, b + 60.0f, p_pos.z - so.y), b, ct, 1.0f)));
	}
	const float shape = MAX(other, body) * (1.0f + MIN(eff, 0.0f));
	// The storm's body its own density whatever the cover and type around it: the tower a cumulus' (0.1 per metre),
	// the anvil ice (thin).
	if (body > other) {
		return shape * 0.1f * thin * p_state.density;
	}
	// Frostbite's measured extinction: stratus about 0.04, cumulus up to 0.1 per metre; a fair sky's clouds a
	// little lighter than a deck's.
	return shape * Math::lerp(0.4f, 1.0f, float(ct.x)) * Math::lerp(0.04f, 0.1f, float(ct.y)) * p_state.density;
}

// The noise volumes take no inputs: made once and kept in the world cache (its key holds the code's fingerprint, so
// a build that changes the noise makes it again). Each one is a few seconds of every launch otherwise, most of it the
// serial rank sort in equalise().
template <typename F>
Vector<float> cached_noise(const char *p_stage, int p_size, int p_channels, F p_make) {
#ifdef MODULE_TERRAIN_DEFORM_ENABLED
	if (WorldCache::is_enabled()) {
		WorldCacheKey key(p_stage);
		const int32_t dims[] = { p_size, p_channels, 1 };
		key.bytes(dims, sizeof(dims));
		const String name = key.finish();
		Vector<float> data;
		data.resize(p_size * p_size * p_size * p_channels);
		if (WorldCache::load(p_stage, name, reinterpret_cast<uint8_t *>(data.ptrw()), sizeof(float) * data.size())) {
			return data;
		}
		data = p_make();
		WorldCache::store(p_stage, name, reinterpret_cast<const uint8_t *>(data.ptr()), sizeof(float) * data.size());
		return data;
	}
#endif
	return p_make();
}

const Vector<float> &shape_noise() {
	MutexLock lock(noise_mutex);
	if (shape_data.is_empty()) {
		shape_data = cached_noise("cloud_shape_noise", SHAPE_SIZE, 1, [] { return make_noise(SHAPE_SIZE, false); });
	}
	return shape_data;
}

Ref<Texture3D> shape_texture() {
	const Vector<float> &data = shape_noise();
	MutexLock lock(noise_mutex);
	if (shape_tex.is_null()) {
		shape_tex = make_texture(data, SHAPE_SIZE);
	}
	return shape_tex;
}

Ref<Texture3D> detail_texture() {
	MutexLock lock(noise_mutex);
	if (detail_tex.is_null()) {
		// (Only the texture is kept: nothing on the CPU reads the detail, and its floats are 34 MB.)
		detail_tex = make_texture(cached_noise("cloud_detail_noise", DETAIL_SIZE, 4, [] { return make_detail(DETAIL_SIZE); }), DETAIL_SIZE, 4);
	}
	return detail_tex;
}

void free_textures() {
	MutexLock lock(noise_mutex);
	shape_tex.unref();
	detail_tex.unref();
}

// The functions above in the sky's shading language. Keep them in step.
const char *GLSL = R"(
// Loops that read the clouds' density are [[dont_unroll]]: unrolled, each trip is a copy of the density (a few thousand
// instructions); the sky's shader had grown to ~360k instructions and ~1.9 MB of code (a minute and more to compile per
// variant, and past the GPU's instruction cache); docs/ideas/clouds.md, compile time (8 Dec).
// What a fair sky lacks (wave clouds, storms, the mid and high sheets, lights) is a constant on the Mobile renderer while it is
// at its default: it makes a version of the sky's passes for each set (docs/ideas/clouds.md, "The kinds of cloud a phone's sky
// lacks"). Forward+ has one such version, for the skies that have all of the hinted uniforms at their defaults, so there each
// more would cost some sky that version.
#if CURRENT_RENDERER == RENDERER_MOBILE
#define HINT_SPECIALIZE_MOBILE : hint_specialize
#else
#define HINT_SPECIALIZE_MOBILE
#endif
uniform sampler3D cloud_shape : filter_linear_mipmap, repeat_enable;
uniform sampler3D cloud_detail : filter_linear_mipmap, repeat_enable;
uniform float cloud_base_height = 1500.0;
uniform float cloud_thickness = 1500.0;
uniform float cloud_top_max = 2875.0;
uniform float cloud_density = 1.0;
uniform float cloud_cover = 0.4;
uniform float cloud_type = 0.3;
uniform float cloud_variation = 0.35;
uniform float cloud_cover_scale = 6000.0;
uniform float cloud_shape_scale = 3000.0;
uniform vec2 cloud_drift = vec2(0.0);
uniform vec2 cloud_shear = vec2(0.0); // m, the tops' lean one thickness up (shear_offset() on the CPU)
uniform float cloud_size_mix = 0.0; // 0..1, how much of the large clouds' read (shape_at() on the CPU)
// Step 3e: the cover noise's time in lifetimes (below 0: frozen), how far the shape's second read has slid
// (xy) and the detail noise risen (z), in texture units, wrapped.
uniform float cloud_evolve = -1.0;
uniform vec3 cloud_churn = vec3(0.0);
uniform int cloud_storm_count HINT_SPECIALIZE_MOBILE = 0;
// cloud_storm_count while any storm is deep or has an outflow, else 0 (showers alone): bounds the loops of what only those
// have, the body with its flanking line and anvil, and the shelf cloud (a shower's are zero).
uniform int cloud_storm_deep_count : hint_specialize = 0;
uniform vec4 cloud_storms[8];
// Each storm's own cloud base (m; <= 0: cloud_base_height), and the lowest base of all (the march's bounds).
uniform float cloud_storm_base[8];
uniform float cloud_storm_rain[8]; // peak mm/h times growth (round 8)
uniform float cloud_storm_outflow[8]; // m/s
uniform float cloud_storm_deep[8]; // State::storm_deep: only deep convection has a body, anvil and shield
uniform float cloud_storm_type[8]; // State::storm_type: the cloud type each raises the sky to
uniform float cloud_storm_snow[8]; // share falling as snow
uniform vec2 cloud_storm_dir = vec2(1.0, 0.0); // the way the storms move
uniform vec3 cloud_air = vec3(15.0, 0.6, 0.0); // ground temperature (C), relative humidity, its height (m)
uniform float cloud_scud : hint_specialize = 0.0; // State::scud
uniform vec2 cloud_rain_slant = vec2(0.0); // horizontal metres per metre of fall (the low wind over the drops' 7 m/s)
uniform vec2 cloud_storm_slant = vec2(0.0); // the same against a storm cell riding the steering wind (WeatherMap3D)
uniform float cloud_base_min = 1500.0;
// Density effectors (WeatherMap3D.add_cloud_effector): world centre and radius (m), strength (> 0 adds cloud).
uniform int cloud_effector_count : hint_specialize = 0;
uniform vec4 cloud_effectors[8];
uniform float cloud_effector_strength[8];
// Point lights in the clouds (WeatherMap3D.add_cloud_light): world position and reach (m), linear colour times energy.
uniform int cloud_light_count HINT_SPECIALIZE_MOBILE = 0;
uniform vec4 cloud_lights[8];
uniform vec3 cloud_light_colors[8];
// Nubis Cubed's sharpening exponent at a cloud's thin edge (1: none).
uniform float cloud_edge_sharpness = 0.45;
uniform float cloud_cumulus_warp = 0.25; // the detail's domain warp on cumulus, of the full (wc_extinction_p)
uniform float cloud_storm_shell = 120.0; // m, the storm tower's tenuous edge shell (wc_storm_tower)
uniform float cloud_storm_shell_density = 0.0015; // 1/m in it
// How deep the detail noise erodes the shape (Nubis's erosion), on its base depth.
uniform float cloud_detail_strength = 1.5;
// How deep the turrets cut into each cumulus: billows at the cloud's own scale over its top half and down its sides
// (cauliflower crests; 0: one smooth dome).
uniform float cloud_turret_strength = 0.9;
// The cumulus cells' size (m): each holds at most one cloud (State::cell_size).
uniform float cloud_cell_size = 1200.0;
uniform bool cloud_cell_prune = true; // wc_cells' neighbour test (an A/B switch for profiling; exact either way)
uniform bool cloud_cell_bound = true; // wc_cells' bound before a cloud's bumps (an A/B switch for profiling; exact either way)
// The cells' reach (WeatherMap3D bakes it each frame): per texel of the cell lattice (q, cell units, 8 texels a cell),
// bit (j + 1) * 3 + (i + 1) set where neighbour (i, j) of the texel's cell can hold a cloud reaching into the texel,
// now or a few frames on (the largest outline the cell's draw can have). wc_cells walks only those: the same clouds,
// without the hashes and tests of the neighbours that cannot reach. info: the window's corner (cells), its width
// (cells), on. Outside the window, or where the texel's corner (g, b) is not the window's, every neighbour is walked.
uniform sampler2D cloud_cell_mask : filter_nearest, repeat_disable;
uniform vec4 cloud_cell_mask_info = vec4(0.0);
// The cell table (WeatherMap3D.cloud_cell_table, weather_cloud_cell_mask.cpp): per cell of the same window, the draw wc_cells
// makes for it (its cloud's middle, size, draw, age, the hashes it reads and its three bumps), and its cover, type and
// base at its middle, baked for the frame's evolve. info: corner (cells), cells across, the evolve baked for.
uniform sampler2D cloud_cell_table : filter_nearest, repeat_disable;
uniform vec4 cloud_cell_table_info = vec4(0.0);
uniform bool cloud_cell_table_on = true; // 0: the draws computed per sample (an A/B switch)
// Stratocumulus cells (State::sc_*): the wind's direction, the roll stretch along it, the cell size (m).
uniform vec4 cloud_sc = vec4(1.0, 0.0, 1.0, 1800.0);
// The high layer (State::high_*).
uniform float cloud_high_cover HINT_SPECIALIZE_MOBILE = 0.0;
uniform float cloud_high_height = 8000.0;
uniform float cloud_high_tau = 1.0;
uniform float cloud_high_scale = 24000.0;
uniform vec2 cloud_high_drift = vec2(0.0);
uniform vec2 cloud_high_dir = vec2(1.0, 0.0);
uniform float cloud_high_cc = 0.0;
// The mid layer (State::mid_*).
uniform float cloud_mid_cover HINT_SPECIALIZE_MOBILE = 0.0;
uniform float cloud_mid_height = 4500.0;
uniform float cloud_mid_thickness = 400.0;
uniform float cloud_mid_tau = 4.0;
uniform float cloud_mid_scale = 12000.0;
uniform vec2 cloud_mid_drift = vec2(0.0);
uniform vec2 cloud_mid_dir = vec2(1.0, 0.0);

float wc_hash2(int x, int y) {
	uint h = uint(x) * 2376512323u ^ uint(y) * 3625334849u;
	h ^= h >> 13u;
	h *= 1540483477u;
	h ^= h >> 15u;
	return float(h & 16777215u) / 16777215.0;
}

float wc_value_noise(vec2 p) {
	vec2 f = floor(p);
	ivec2 i = ivec2(f);
	vec2 t = p - f;
	t = t * t * (3.0 - 2.0 * t);
	float a = wc_hash2(i.x, i.y);
	float b = wc_hash2(i.x + 1, i.y);
	float c = wc_hash2(i.x, i.y + 1);
	float d = wc_hash2(i.x + 1, i.y + 1);
	return mix(mix(a, b, t.x), mix(c, d, t.x), t.y);
}

vec2 wc_rotate(vec2 p) {
	return vec2(0.8 * p.x - 0.6 * p.y, 0.6 * p.x + 0.8 * p.y);
}

vec2 wc_slice_offset(int k, int o) {
	return vec2(wc_hash2(k, 7 + o), wc_hash2(k, 13 + o)) * 4096.0;
}

float wc_evolving_value_noise(vec2 q, float t, int o) {
	float k = floor(t);
	int ki = int(k);
	float w = smoothstep(0.0, 1.0, t - k);
	float a = wc_value_noise(q + wc_slice_offset(ki, o)) - 0.5;
	float b = wc_value_noise(q + wc_slice_offset(ki + 1, o)) - 0.5;
	return clamp(0.5 + (a * (1.0 - w) + b * w) / sqrt((1.0 - w) * (1.0 - w) + w * w), 0.0, 1.0);
}

float wc_cover_noise_at(vec2 xz, float p_scale) {
	vec2 p = (xz - cloud_drift) / max(p_scale, 1.0);
	float v = 0.0;
	float amp = 0.5;
	float norm = 0.0;
	float rate = 1.0;
	vec2 q = wc_rotate(p);
	for (int o = 0; o < 4; o++) {
		vec2 qo = q + vec2(17.1, 31.7) * float(o);
		v += amp * (cloud_evolve < 0.0 ? wc_value_noise(qo) : wc_evolving_value_noise(qo, cloud_evolve * rate + 0.37 * float(o), o));
		norm += amp;
		amp *= 0.5;
		rate *= 1.6031;
		q = wc_rotate(q) * 2.03;
	}
	return v / norm;
}

// The low cloud's stretched frame (wind_stretch() on the CPU): x, z of the wind's direction, and the stretch.
uniform vec3 cloud_stretch = vec3(1.0, 0.0, 1.0);

vec2 wc_stretch(vec2 xz) {
	vec2 q = xz - cloud_drift;
	return xz + cloud_stretch.xy * (dot(q, cloud_stretch.xy) * (1.0 / max(cloud_stretch.z, 1.0) - 1.0));
}

float wc_cover_noise(vec2 xz) {
	return wc_cover_noise_at(wc_stretch(xz), cloud_cover_scale);
}

// The cover map (WeatherMap3D's cover map bake): wc_cover_type's two noises baked round the camera in the drifting
// frame, so a read is two filtered fetches instead of sixteen value noises (Nubis reads its weather map from a
// texture, Unreal's clouds a top-down conservative density). The cover channel (r) on the stretched frame, the
// cluster channel (g) unstretched; two bakes a few seconds of evolution apart, blended toward b. Outside either
// bake, or with the map off, the noises are computed here as before.
uniform sampler2D cloud_cover_map_a : filter_linear, repeat_disable;
uniform sampler2D cloud_cover_map_b : filter_linear, repeat_disable;
uniform vec4 cloud_cover_map_a_rect = vec4(0.0); // m: the cover channel's corner (stretched frame), the cluster channel's
uniform vec4 cloud_cover_map_b_rect = vec4(0.0);
uniform vec3 cloud_cover_map_info = vec3(1.0, 0.0, 0.0); // m across, the blend toward b, on

bool wc_cover_map(vec2 xz, out vec2 r_n) {
	r_n = vec2(0.5);
	if (cloud_cover_map_info.z < 0.5) {
		return false;
	}
	vec4 q = vec4(wc_stretch(xz) - cloud_drift, xz - cloud_drift);
	vec4 a = (q - cloud_cover_map_a_rect) / cloud_cover_map_info.x;
	vec4 b = (q - cloud_cover_map_b_rect) / cloud_cover_map_info.x;
	// Half a texel in from the edges, where the filter would clamp.
	const float m = 0.5 / 1024.0; // WeatherMap3D::kCoverMapResolution
	if (any(lessThan(min(a, b), vec4(m))) || any(greaterThan(max(a, b), vec4(1.0 - m)))) {
		return false;
	}
	r_n.x = mix(textureLod(cloud_cover_map_a, a.xy, 0.0).r, textureLod(cloud_cover_map_b, b.xy, 0.0).r, cloud_cover_map_info.y);
	r_n.y = mix(textureLod(cloud_cover_map_a, a.zw, 0.0).g, textureLod(cloud_cover_map_b, b.zw, 0.0).g, cloud_cover_map_info.y);
	return true;
}

// (1 - w) a + w b of two even values, evened out again by its CDF (a trapezoid), so cover still means share of sky
// (even_mix() on the CPU).
float wc_even_mix(float a, float b, float w) {
	float x = (1.0 - w) * a + w * b;
	float lo = min(w, 1.0 - w);
	float hi = max(w, 1.0 - w);
	if (lo < 1e-4) {
		return x;
	}
	if (x < lo) {
		return x * x / (2.0 * lo * hi);
	}
	if (x > hi) {
		return 1.0 - (1.0 - x) * (1.0 - x) / (2.0 * lo * hi);
	}
	return (x - 0.5 * lo) / hi;
}

// The shape noise read twice, turned and at two scales with an irrational ratio, evened out again
// (shape_at() on the CPU): no tile repeats.
float wc_shape(vec3 p, float p_step) {
	vec2 xz = (wc_stretch(p.xz) - cloud_drift) / cloud_shape_scale;
	// Stretched 1.4 times in height: towers, but not so tall that a cloud is one column through the
	// whole layer, cut flat at its base and top (slabs with vertical walls).
	float y = p.y * 0.7 / cloud_shape_scale;
	vec2 a = wc_rotate(xz);
	vec2 b = wc_rotate(wc_rotate(xz)) * 0.618034 + vec2(0.37, 0.71);
	float lod = log2(p_step / (cloud_shape_scale / 128.0));
	float na = textureLod(cloud_shape, vec3(a.x, y, a.y), max(lod, 0.0)).r;
	float nb = textureLod(cloud_shape, vec3(b.x + cloud_churn.x, y * 0.618034 + 0.53, b.y + cloud_churn.y), max(lod + log2(0.618034), 0.0)).r;
	float s = na + nb;
	float n = s < 1.0 ? 0.5 * s * s : 1.0 - 0.5 * (2.0 - s) * (2.0 - s);
	if (cloud_size_mix <= 0.0) {
		return n;
	}
	// Large clouds among the small (shape_at() on the CPU): a third read 2.618 times larger, weighted by a
	// slow noise, so some stretches hold a few big cumulus and others many small ones. One feature size cut
	// by one threshold gave a sky of puffs all one size, packed in rows to the horizon; fair-weather cumulus
	// sizes run over a decade (Plank 1969: an exponential size distribution).
	vec2 c = wc_rotate(vec2(-xz.y, xz.x)) * 0.381966 + vec2(0.19, 0.83);
	float nc = textureLod(cloud_shape, vec3(c.x - cloud_churn.y, y * 0.381966 + 0.29, c.y + cloud_churn.x), max(lod + log2(0.381966), 0.0)).r;
	float w = cloud_size_mix * 0.75 * smoothstep(0.25, 0.75, wc_value_noise(xz * 0.31 + vec2(41.3, 17.9)));
	return wc_even_mix(n, nc, w);
}

float wc_top_height(float t) {
	return cloud_thickness * mix(0.25, 1.0, smoothstep(0.0, 0.7, t)) * (1.0 + 4.0 * smoothstep(0.8, 1.0, t));
}

// A storm's cumulonimbus body (storm_body_at() on the CPU, which explains it).
float wc_mammatus_depth(vec2 xz) {
	vec2 q = (xz - cloud_high_drift) / 1600.0;
	ivec2 g = ivec2(floor(q));
	float dep = 0.0;
	for (int j = -1; j <= 1; j++) {
		for (int i = -1; i <= 1; i++) {
			ivec2 c = g + ivec2(i, j);
			vec2 cp = vec2(c) + vec2(wc_hash2(c.x + 811, c.y - 3373), wc_hash2(c.x - 2939, c.y + 617));
			float h = wc_hash2(c.x + 4127, c.y + 9133);
			float h2 = wc_hash2(c.x - 6143, c.y + 2207);
			if (h2 < 0.2) {
				continue;
			}
			float r = length(q - cp) / (0.45 + 0.4 * h);
			float bell = max(1.0 - r * r, 0.0);
			dep = max(dep, (0.25 + 0.75 * h2) * bell * sqrt(bell));
		}
	}
	return 900.0 * dep * smoothstep(0.3, 0.65, wc_value_noise(q * 0.27 + vec2(17.3, 5.1)));
}

// A storm's tower (storm_tower() on the CPU, which explains it).
float wc_storm_tower(vec2 d, float y, float r, float h, float n, int seed, out float r_shell) {
	float hh = y / h;
	float jitter = 0.15 * (n - 0.45);
	// Tapering, lumpy updraft (storm_tower() on the CPU): broad low down, narrowing toward the top, its radius
	// wandering round the axis and up it so no stretch of wall is a straight cylinder.
	float th0 = dot(d, d) > 1.0 ? atan(d.y, d.x) : 0.0;
	float sd = float(seed) * 2.3;
	float lump = 0.14 * sin(3.0 * th0 + 4.0 * hh + sd) + 0.09 * sin(5.0 * th0 - 7.0 * hh + 1.7 * sd) + 0.06 * sin(2.0 * th0 + 11.0 * hh - sd);
	float rc = mix(0.95, 0.68, smoothstep(0.05, 1.0, hh)) * (1.0 + lump) * sqrt(1.0 - 0.85 * smoothstep(0.65, 1.0, hh));
	// The edge transition zone (the cloud's "twilight zone", Koren et al. 2007; the subsiding shell of entrained air
	// round a cumulus, Heus and Jonker 2008): a tenuous shell a few hundred metres deep, of evaporating droplets, round
	// the dense body. Seen against the sun it is what glows (the silver lining: forward scattering through an
	// optical depth near 1, Bouthors et al. 2008); without it the body's edge is metres thick and its rim sub-pixel.
	float sh = cloud_storm_shell / (r * rc);
	float x0 = length(d) / (r * rc) - jitter;
	// Blended as metaballs (Wyvill et al. 1986; storm_tower() on the CPU): each part's field (1 - (0.7 x)^2)^2, summed,
	// the outline where the sum is a quarter (each part's own radius alone), so turrets fuse into the wall with
	// fillets, cauliflower, instead of balls stuck on a column.
	float c0 = max(1.0 - 0.49 * x0 * x0, 0.0);
	float f = c0 * c0;
	r_shell = 1.0 - smoothstep(0.9, 1.0 + sh, x0);
	for (int k = 0; k < 17; k++) {
		int ks = seed * 17 + k;
		float hk = k < 16 ? 0.06 + 0.052 * float(k) : 0.86;
		float rk = k < 16 ? (0.26 + 0.16 * wc_hash2(ks, 3301)) * mix(1.0, 0.75, hk) : 0.42;
		rk = min(rk, (0.99 - hk) * h / r);
		// A turret out of reach in height adds nothing (its field and its shell are both zero past these), so it is
		// skipped before its bearing and trig: most of the seventeen at any one height (storm_tower() on the CPU).
		if (abs(y - hk * h) / (r * rk) - jitter >= max(1.43, 1.0 + cloud_storm_shell / (r * rk))) {
			continue;
		}
		float th = 6.28318531 * wc_hash2(ks, 7919);
		float lk = 0.14 * sin(3.0 * th + 4.0 * hk + sd) + 0.09 * sin(5.0 * th - 7.0 * hk + 1.7 * sd) + 0.06 * sin(2.0 * th + 11.0 * hk - sd);
		float o = k < 16 ? mix(0.95, 0.68, smoothstep(0.05, 1.0, hk)) * (1.0 + lk) * (0.72 + 0.2 * wc_hash2(ks, 104729)) : 0.1;
		vec3 q = vec3(d.x / r - o * cos(th), (y - hk * h) / r, d.y / r - o * sin(th));
		float xk = length(q) / rk - jitter;
		float ck = max(1.0 - 0.49 * xk * xk, 0.0);
		f += ck * ck;
		r_shell = max(r_shell, 1.0 - smoothstep(0.88, 1.0 + cloud_storm_shell / (r * rk), xk));
	}
	return smoothstep(0.18, 0.32, f);
}

// The flanking line (storm_flank_dir() on the CPU): its towers step down from the main updraft along the storm's
// rear flank, across its motion and a little behind it.
vec2 wc_storm_flank_dir() {
	vec2 m = cloud_storm_dir;
	return normalize(-0.55 * m + vec2(-m.y, m.x));
}

float wc_storm_body(vec3 p, float b, float n, float p_step, out float r_near, out float r_thin, out float r_shell) {
	float best = 0.0;
	r_near = 0.0;
	r_thin = 1.0;
	r_shell = 0.0;
	vec2 dir = cloud_high_dir;
	for (int i = 0; i < min(cloud_storm_deep_count, 8); i++) {
		vec4 s = cloud_storms[i];
		s.w *= cloud_storm_deep[i]; // deep convection only (storm_body_at() on the CPU)
		if (s.w <= 0.01) {
			continue;
		}
		float cold = mix(0.45, 1.0, smoothstep(-10.0, 20.0, cloud_air.x)); // shallower in cold air (storm_body_at() on the CPU)
		float hgt = wc_top_height(1.0) * s.w * cold;
		float r = max(s.z, 0.3 * hgt); // the body no narrower than 0.6 of its height (storm_body_at() on the CPU)
		vec2 d = p.xz - s.xy;
		float a = dot(d, dir) / r;
		float c = (d.x * -dir.y + d.y * dir.x) / r;
		float hh = (p.y - b) / hgt;
		float ax = length(d - dir * (r * 0.3 * hh * hh)) / r;
		r_near = max(r_near, (1.0 - smoothstep(2.6, 3.8, ax)) * s.w);
		float e = 0.0;
		float k = 1.0;
		if (hh > 0.0 && hh < 1.0 && ax < 2.4) {
			float shell_i;
			e = wc_storm_tower(d - dir * (r * 0.3 * hh * hh), p.y - b, r, hgt, n, i, shell_i);
			r_shell = max(r_shell, shell_i * s.w * smoothstep(0.0, 0.03, hh) * (1.0 - smoothstep(0.9, 1.0, hh)));
		}
		// The flanking line: three towers stepping down from the main one (storm_body_at() on the CPU).
		for (int j = 0; j < 3; j++) {
			float fj = float(j);
			float hj = hgt * (0.55 - 0.15 * fj);
			float rj = r * (0.42 - 0.075 * fj);
			vec2 dj = d - wc_storm_flank_dir() * (r * (1.15 + 0.7 * fj));
			// Gated at the tower's full reach (its widest turret's offset and radius, about 1.9 of its own; plus the edge
			// shell): at 1.3 the gate cut its outer turrets off flat.
			float reach_j = 1.9 * rj + cloud_storm_shell;
			if (p.y > b && p.y < b + hj && dot(dj, dj) < reach_j * reach_j) {
				float shell_j;
				float ej = wc_storm_tower(dj, p.y - b, rj, hj, n, 8 + 3 * i + j, shell_j);
				e = max(e, ej * s.w);
				r_shell = max(r_shell, shell_j * s.w * smoothstep(0.0, 0.05, (p.y - b) / hj) * (1.0 - smoothstep(0.85, 1.0, (p.y - b) / hj)));
			}
		}
		float a_s = a / cold;
		if (a > -2.0 && a_s < 7.5) {
			float frac = 0.97 - (0.17 - 0.1 * smoothstep(0.0, 6.0, a_s));
			float w = 1.1 + 0.45 * max(a_s + 0.9, 0.0); // fanning out downwind (storm_body_at() on the CPU)
			float overhang = smoothstep(2.0, 3.0, ax) * (1.0 - 0.7 * smoothstep(0.6, 0.95, cloud_air.y)) * (1.0 - smoothstep(0.5, 0.75, abs(c) / w));
			float sag = overhang > 0.0 ? wc_mammatus_depth(p.xz) * overhang * smoothstep(-0.5, 1.0, a_s) * (1.0 - smoothstep(4.0, 6.0, a_s)) : 0.0;
			float hb = b + frac * hgt - sag;
			float ht = b + 0.97 * hgt;
			if (p.y > hb && p.y < ht) {
				float hv = (p.y - hb) / max(ht - hb, 1.0);
				float up_edge = -0.9 - 0.3 * sqrt(max(1.0 - (2.0 * hv - 1.0) * (2.0 * hv - 1.0), 0.0)) - 0.25 * (n - 0.5); // rounded (storm_body_at() on the CPU)
				float horiz = (1.0 - smoothstep(0.85, 1.0, abs(c) / w + 0.3 * (n - 0.5))) * smoothstep(up_edge - 0.12, up_edge, a) * (1.0 - smoothstep(5.0, 7.0, a_s + 2.0 * (n - 0.5)));
				float vert = smoothstep(hb, hb + 30.0, p.y) * (1.0 - smoothstep(ht - 60.0, ht, p.y));
				float ea = 0.55 * horiz * vert; // ice: thin by the density (storm_body_at() on the CPU)
				if (ea > e) {
					e = ea;
					k = 0.15 * (1.0 - 0.7 * smoothstep(1.0, 6.0, a_s));
					k = max(k, 0.25 * overhang * smoothstep(-0.5, 1.0, a_s) * (1.0 - smoothstep(4.0, 6.0, a_s)));
				}
			}
		}
		if (e > best) {
			best = e;
			r_thin = k;
		}
	}
	return best;
}

// A storm's shelf cloud: how far its gust front lowers the base at xz (shelf_drop() on the CPU).
float wc_shelf_drop(int i, vec2 xz) {
	float o = cloud_storm_outflow[i];
	if (o <= 0.0) {
		return 0.0;
	}
	vec4 s = cloud_storms[i];
	vec2 d = xz - s.xy;
	float rr = length(d);
	if (rr < 1.0) {
		return 0.0;
	}
	float x = rr / s.z;
	float g = 1.3 + 0.015 * min(o, 15.0) + 0.4 * (wc_value_noise(d / 1500.0 + vec2(41.7, 13.9)) - 0.5);
	float arc = smoothstep(0.45, 0.85, dot(d, cloud_storm_dir) / rr);
	float wedge = smoothstep(0.8, g - 0.05, x) * (1.0 - smoothstep(g - 0.05, g + 0.04, x));
	float lumps = 0.6 + 0.4 * wc_value_noise(d / 700.0 + vec2(5.3, 27.1)); // a lumpy underside (shelf_drop() on the CPU)
	return 450.0 * min(o / 15.0, 1.0) * s.w * arc * wedge * lumps;
}

uniform sampler2D cloud_lake_field : filter_linear, repeat_disable;
uniform vec4 cloud_lake_rect = vec4(0.0); // corner x, z, size (m), texels across
uniform vec4 cloud_lake : hint_specialize = vec4(0.0); // instability, rolls share, roll spacing (m), top over the base (m)
uniform vec2 cloud_lake_dir = vec2(1.0, 0.0);

// Lake-effect cloud (lake_effect_at() on the CPU).
float wc_lake_effect(vec2 xz) {
	if (cloud_lake.x <= 0.0 || cloud_lake_rect.z <= 0.0) {
		return 0.0;
	}
	vec2 uv = (xz - cloud_lake_rect.xy) / cloud_lake_rect.z;
	if (uv.x <= 0.0 || uv.y <= 0.0 || uv.x >= 1.0 || uv.y >= 1.0) {
		return 0.0;
	}
	// Cubic B-spline across the field's cells (four bilinear reads; Sigg and Hadwiger 2005, as wc_wave_eta()): the band's
	// edge is a contour of this field, and read bilinearly it was a polygon of straight runs, which the cumulus over it
	// stood up as flat vertical facets (smear columns down the band's cloud base).
	float n = cloud_lake_rect.w;
	vec2 st = clamp(uv * n - 0.5, vec2(0.0), vec2(n - 1.0));
	vec2 i0 = floor(st);
	vec2 f = st - i0;
	vec2 f2 = f * f;
	vec2 f3 = f2 * f;
	vec2 w0 = (1.0 - 3.0 * f + 3.0 * f2 - f3) / 6.0;
	vec2 w1 = (4.0 - 6.0 * f2 + 3.0 * f3) / 6.0;
	vec2 w2 = (1.0 + 3.0 * f + 3.0 * f2 - 3.0 * f3) / 6.0;
	vec2 w3 = f3 / 6.0;
	vec2 g0 = w0 + w1;
	vec2 g1 = w2 + w3;
	vec2 c0 = (i0 - 1.0 + w1 / g0 + 0.5) / n;
	vec2 c1 = (i0 + 1.0 + w3 / g1 + 0.5) / n;
	vec2 v = (g0.y * (g0.x * textureLod(cloud_lake_field, c0, 0.0) + g1.x * textureLod(cloud_lake_field, vec2(c1.x, c0.y), 0.0)) + g1.y * (g0.x * textureLod(cloud_lake_field, vec2(c0.x, c1.y), 0.0) + g1.x * textureLod(cloud_lake_field, c1, 0.0))).rg;
	float grow = cloud_lake.x * smoothstep(10.0, 50.0, v.x);
	if (grow <= 0.0) {
		return 0.0;
	}
	float along = dot(xz, cloud_lake_dir);
	float across = dot(xz, vec2(-cloud_lake_dir.y, cloud_lake_dir.x));
	float lambda = max(cloud_lake.z, 500.0);
	float rolls = 0.5 + 0.5 * cos(6.2831853 * across / lambda + 6.0 * (wc_value_noise(vec2(along / 20000.0, across / (2.0 * lambda))) - 0.5));
	float band = smoothstep(0.7, 0.97, v.y);
	float pattern = mix(band, rolls, cloud_lake.y) + 0.25 * (wc_value_noise(xz / 6000.0 + vec2(17.3, 5.1)) - 0.5);
	return grow * smoothstep(0.4, 0.8, pattern);
}

// The cover from its two noises (the wide one, the clusters'), without the storms' and the lakes' shares.
float wc_cover_of(vec2 p_n) {
	float cover = clamp(cloud_cover + (p_n.x - 0.5) * 2.0 * cloud_variation * min(1.0, 2.5 * cloud_cover), 0.0, 1.0);
	// Clusters (cover_type_at() on the CPU): the threshold wanders by cloud-sized patches, so neighbouring
	// clouds come out large and merged or small and few. One threshold over the whole sky cut the shape noise
	// into a field of puffs all one size. Overcast decks keep theirs.
	return clamp(cover * mix(clamp(1.0 + 4.0 * (p_n.y - 0.5), 0.15, 1.9), 1.0, smoothstep(0.5, 0.85, cover)), 0.0, 1.0);
}

vec2 wc_cover_type(vec2 xz) {
	vec2 nm;
	if (!wc_cover_map(xz, nm)) {
		nm.x = cloud_variation > 0.0 ? wc_cover_noise(xz) : 0.5;
		nm.y = wc_cover_noise_at(xz + vec2(5311.0, 2719.0), cloud_shape_scale * 1.3);
	}
	float cover = wc_cover_of(nm);
	float t = cloud_type;
	for (int i = 0; i < min(cloud_storm_count, 8); i++) {
		vec4 s = cloud_storms[i];
		vec2 d = xz - s.xy;
		float x2 = dot(d, d) / (s.z * s.z);
		float wide = exp(-x2 / (1.6 * 1.6)) * s.w;
		cover = 1.0 - (1.0 - cover) * (1.0 - wide);
		t = max(t, cloud_storm_type[i] * wide);
		// The shelf: one continuous wedge under the storm's own tower (cover_type_at() on the CPU).
		if (cloud_storm_deep_count > 0) {
			cover = max(cover, 0.95 * wc_shelf_drop(i, xz) / 450.0);
		}
	}
	float lake = wc_lake_effect(xz);
	if (lake > 0.0) {
		cover = 1.0 - (1.0 - cover) * (1.0 - 0.8 * lake);
		t = max(t, 0.75 * lake);
	}
	return vec2(cover, t);
}

// How high a storm's column reaches over xz, as a cloud type (storm_column_type() on the CPU).
float wc_storm_column(vec2 xz) {
	float t = 0.0;
	for (int i = 0; i < min(cloud_storm_deep_count, 8); i++) {
		vec4 s = cloud_storms[i];
		s.w *= cloud_storm_deep[i];
		float r = max(s.z, 0.3 * wc_top_height(1.0) * s.w * mix(0.45, 1.0, smoothstep(-10.0, 20.0, cloud_air.x))); // as wc_storm_body()
		t = max(t, s.w * (1.0 - smoothstep(5.0, 5.6, length(xz - s.xy - cloud_high_dir * (3.2 * r)) / r)));
		t = max(t, 0.95 * s.w * (1.0 - smoothstep(3.0, 3.4, length(xz - s.xy) / r))); // the flanking line
	}
	return t;
}

// The cloud base over xz (base_at() on the CPU): cloud_base_height, blended to each storm's own base.
float wc_base_at(vec2 xz) {
	float b = cloud_base_height;
	for (int i = 0; i < min(cloud_storm_count, 8); i++) {
		if (cloud_storm_base[i] <= 0.0) {
			continue;
		}
		vec4 s = cloud_storms[i];
		vec2 d = xz - s.xy;
		b = mix(b, cloud_storm_base[i], smoothstep(0.005, 0.1, exp(-dot(d, d) / (s.z * s.z) / (1.6 * 1.6))));
	}
	for (int i = 0; i < min(cloud_storm_deep_count, 8); i++) {
		b -= wc_shelf_drop(i, xz);
	}
	return b;
}

// The high layer's cover (high_cover_at() on the CPU).
float wc_high_cover(vec2 xz) {
	float c = 0.0;
	if (cloud_high_cover > 0.001) {
		float n = wc_cover_noise_at(xz + vec2(9137.0, 3301.0) - (cloud_high_drift - cloud_drift), cloud_high_scale);
		c = clamp((n - (1.0 - cloud_high_cover)) / max(cloud_high_cover, 0.001) * 1.5, 0.0, 1.0) * min(1.0, 2.0 * cloud_high_cover);
	}
	for (int i = 0; i < cloud_storm_count; i++) {
		vec4 s = cloud_storms[i];
		s.w *= cloud_storm_deep[i];
		// Past the anvil, from the body's radius (high_cover_at() on the CPU).
		float r = max(s.z, 0.3 * wc_top_height(1.0) * s.w * mix(0.45, 1.0, smoothstep(-10.0, 20.0, cloud_air.x)));
		vec2 d = xz - s.xy;
		float a = dot(d, cloud_high_dir) / r;
		vec2 e = d - cloud_high_dir * (7.0 * r);
		c = 1.0 - (1.0 - c) * (1.0 - exp(-dot(e, e) / (16.0 * r * r)) * smoothstep(4.0, 6.5, a) * s.w);
	}
	return c;
}

// The mid layer's cover (mid_cover_at() on the CPU).
// mid_warp() on the CPU: the mid layer's cover read through a kilometre's warp (no rectangular patches).
vec2 wc_mid_warp(vec2 q) {
	return 1200.0 * (vec2(wc_value_noise(q / 3000.0 + vec2(1.3, 7.1)), wc_value_noise(q / 3000.0 + vec2(6.2, 2.8))) - 0.5);
}

float wc_mid_cover(vec2 xz) {
	float c = 0.0;
	if (cloud_mid_cover > 0.001) {
		float n = wc_cover_noise_at(xz + wc_mid_warp(xz - cloud_mid_drift) + vec2(4721.0, 8363.0) - (cloud_mid_drift - cloud_drift), cloud_mid_scale);
		c = clamp((n - (1.0 - cloud_mid_cover)) / max(cloud_mid_cover, 0.001) * 1.5, 0.0, 1.0) * min(1.0, 2.0 * cloud_mid_cover);
	}
	for (int i = 0; i < cloud_storm_count; i++) {
		vec4 s = cloud_storms[i];
		vec2 centre = s.xy + cloud_high_dir * (1.2 * s.z);
		vec2 d = xz - centre;
		c = 1.0 - (1.0 - c) * (1.0 - 0.6 * exp(-dot(d, d) / (4.0 * s.z * s.z)) * s.w);
	}
	return c;
}

// Stratocumulus (sc_share(), sc_cells_at() on the CPU, which explain them).
float wc_sc_share(float t) {
	return smoothstep(0.06, 0.14, t) * (1.0 - smoothstep(0.3, 0.42, t));
}

float wc_sc_cells(vec2 xz) {
	vec2 q0 = xz - cloud_drift;
	vec2 d = cloud_sc.xy;
	vec2 q = vec2(dot(q0, d) / (cloud_sc.w * cloud_sc.z), dot(q0, vec2(-d.y, d.x)) / cloud_sc.w);
	q += 0.35 * (vec2(wc_value_noise(q * 1.7 + vec2(3.1, 5.7)), wc_value_noise(q * 1.7 + vec2(8.3, 1.9))) - 0.5); // sc_cells_at(): bent borders
	int gx = int(floor(q.x));
	int gz = int(floor(q.y));
	float f1 = 9.0;
	float f2 = 9.0;
	for (int j = -1; j <= 1; j++) {
		for (int i = -1; i <= 1; i++) {
			vec2 c = vec2(float(gx + i) + wc_hash2(gx + i + 4057, gz + j - 911), float(gz + j) + wc_hash2(gx + i - 6311, gz + j + 2207));
			float dist = length(q - c);
			if (dist < f1) {
				f2 = f1;
				f1 = dist;
			} else if (dist < f2) {
				f2 = dist;
			}
		}
	}
	return smoothstep(0.0, 0.7, f2 - f1);
}

// Density effectors (effector_at() on the CPU, which explains them).
float wc_effector(vec3 p) {
	float e = 0.0;
	for (int i = 0; i < min(cloud_effector_count, 8); i++) {
		vec4 f = cloud_effectors[i];
		float d = distance(f.xyz, p);
		if (d < f.w) {
			e += cloud_effector_strength[i] * (1.0 - d / f.w);
		}
	}
	return clamp(e, -1.0, 1.0);
}

// Wave clouds (wave_extinction_at() on the CPU, which explains them). The field's four levels are its RGBA.
uniform sampler2D cloud_wave_field : filter_linear, repeat_disable;
uniform vec4 cloud_wave_rect = vec4(0.0); // corner x, z, size (m), texels across
uniform vec4 cloud_wave_levels = vec4(2000.0, 3500.0, 5000.0, 7000.0);
uniform vec4 cloud_wave_slab HINT_SPECIALIZE_MOBILE = vec4(0.0); // m, where wave cloud can form: round the mid layer (x..y), above (z..w)

float wc_wave_eta(vec3 p) {
	vec2 uv = (p.xz - cloud_wave_rect.xy) / cloud_wave_rect.z;
	if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) {
		return 0.0;
	}
	// Cubic B-spline across the 400 m cells (four bilinear reads; Sigg and Hadwiger 2005, GPU Gems 2 ch. 20): a lens's
	// edge is a contour of this field, and bilinear made it a polygon of straight runs (boxy lenses, stepped ends).
	float n = cloud_wave_rect.w;
	vec2 st = uv * n - 0.5;
	vec2 i0 = floor(st);
	vec2 f = st - i0;
	vec2 f2 = f * f;
	vec2 f3 = f2 * f;
	vec2 w0 = (1.0 - 3.0 * f + 3.0 * f2 - f3) / 6.0;
	vec2 w1 = (4.0 - 6.0 * f2 + 3.0 * f3) / 6.0;
	vec2 w2 = (1.0 + 3.0 * f + 3.0 * f2 - 3.0 * f3) / 6.0;
	vec2 w3 = f3 / 6.0;
	vec2 g0 = w0 + w1;
	vec2 g1 = w2 + w3;
	vec2 c0 = (i0 - 1.0 + w1 / g0 + 0.5) / n;
	vec2 c1 = (i0 + 1.0 + w3 / g1 + 0.5) / n;
	vec4 e = g0.y * (g0.x * textureLod(cloud_wave_field, c0, 0.0) + g1.x * textureLod(cloud_wave_field, vec2(c1.x, c0.y), 0.0)) + g1.y * (g0.x * textureLod(cloud_wave_field, vec2(c0.x, c1.y), 0.0) + g1.x * textureLod(cloud_wave_field, c1, 0.0));
	vec4 lv = cloud_wave_levels;
	if (p.y <= lv.x) {
		return e.x;
	} else if (p.y <= lv.y) {
		return mix(e.x, e.y, (p.y - lv.x) / (lv.y - lv.x));
	} else if (p.y <= lv.z) {
		return mix(e.y, e.z, (p.y - lv.y) / (lv.z - lv.y));
	} else if (p.y <= lv.w) {
		return mix(e.z, e.w, (p.y - lv.z) / (lv.w - lv.z));
	}
	return e.w;
}

float wc_wave_layer_rh(float n, float cover, float c) {
	float u = (n - (1.0 - cover)) / max(cover, 0.001);
	float rh = clamp(0.93 + 0.5 * u, mix(0.5, 0.8, smoothstep(0.1, 0.3, cover)), 0.93);
	if (c > 0.001) {
		rh = max(rh, 1.0 - 0.03 * (1.0 - c));
	}
	return rh;
}

// The mid and high layers' cover from a cover noise already read (wc_mid_cover(), wc_high_cover() without the read).
float wc_layer_cover_n(float n, float cover, vec2 xz, bool high) {
	float c = clamp((n - (1.0 - cover)) / max(cover, 0.001) * 1.5, 0.0, 1.0) * min(1.0, 2.0 * cover);
	for (int i = 0; i < cloud_storm_count; i++) {
		vec4 s = cloud_storms[i];
		vec2 centre = s.xy + cloud_high_dir * ((high ? 2.5 : 1.2) * s.z);
		vec2 d = xz - centre;
		c = 1.0 - (1.0 - c) * (1.0 - (high ? 1.0 : 0.6) * exp(-dot(d, d) / ((high ? 9.0 : 4.0) * s.z * s.z)) * s.w);
	}
	return c;
}

// The mid and high layers' moisture at xz, as -ln(rh) (0 where a layer is off). The layers vary over kilometres, so
// the march reads this once a coarse step and only the height part (wc_wave_depression_l()) at each sample.
vec2 wc_wave_layers(vec2 xz) {
	vec2 l = vec2(0.0);
	if (cloud_mid_cover > 0.001) {
		float n = wc_cover_noise_at(xz + vec2(4721.0, 8363.0) - (cloud_mid_drift - cloud_drift), 3.0 * cloud_mid_scale); // wave_dew_depression_at(): broad moisture
		l.x = -log(wc_wave_layer_rh(n, cloud_mid_cover, 0.0));
	}
	if (cloud_high_cover > 0.001) {
		float n = wc_cover_noise_at(xz + vec2(9137.0, 3301.0) - (cloud_high_drift - cloud_drift), cloud_high_scale);
		l.y = -log(wc_wave_layer_rh(n, cloud_high_cover, wc_layer_cover_n(n, cloud_high_cover, xz, true)));
	}
	return l;
}

// The dew point depression at height y, from the layers' moisture (wc_wave_layers()) there.
float wc_wave_depression_l(float y, vec2 l) {
	float dz = y - cloud_air.z;
	float t = cloud_air.x - 0.0065 * dz;
	float tk = t + 273.15;
	float k = tk * tk / 5423.0;
	float rh = clamp(cloud_air.y * (exp(-max(dz, 0.0) / 8000.0) - 0.02) / 0.98, 0.01, 1.0);
	float dep = -log(rh) * k;
	if (cloud_mid_cover > 0.001) {
		float d = (y - cloud_mid_height) / (0.75 * cloud_mid_thickness + 150.0);
		float w = exp(-d * d * d * d) * min(1.0, 4.0 * cloud_mid_cover); // wave_dew_depression_at(): flat-topped
		dep = mix(dep, min(dep, l.x * k), w);
	}
	if (cloud_high_cover > 0.001) {
		float d = (y - cloud_high_height) / 800.0;
		float w = exp(-d * d) * min(1.0, 4.0 * cloud_high_cover);
		dep = mix(dep, min(dep, l.y * k), w);
	}
	return dep;
}

float wc_wave_depression(vec3 p) {
	return wc_wave_depression_l(p.y, wc_wave_layers(p.xz));
}

// r_lift: metres past saturation (the lens's depth there, for the lighting's profile). p_jitter (m) roughens the
// saturation level a little (the sky's striations); the CPU leaves it out.
// The extinction of the water condensed x metres of lift past saturation, at p lifted by eta.
float wc_wave_sigma(vec3 p, float eta, float x) {
	float tc = cloud_air.x - 0.0065 * (p.y - cloud_air.z) - 0.0098 * eta;
	float rate = 2.0e-6 * exp(0.06 * max(tc, -40.0));
	float rho_air = 1.225 * exp(-p.y / 8500.0);
	float ice = clamp((-20.0 - tc) / 10.0, 0.0, 1.0);
	// Adiabatic droplets (Brenguier et al. 2000, "Radiative properties of boundary layer clouds"): the drops form on a
	// fixed number of nuclei, so the radius grows as the cube root of the water and the extinction as its 2/3 power,
	// not linearly. A lens is optically crisp from its first metres (a glassy rim in photographs); with 10 um drops
	// everywhere the rim was a soft gradient tens of metres of lift deep.
	// The radius from the water over a fixed 150 droplets per cm^3 (wave clouds carry 100 to 300, Heymsfield and
	// Miloshevich 1993; 4/3 pi rho_w = 4188.8): about 6 um 150 m past saturation, 2 um 10 m past it. At 10 um the
	// count was some 30 per cm^3, too few: the lens took hundreds of metres to turn opaque and its rim was soft.
	float water = rho_air * rate * x;
	float r_liq = clamp(pow(water / (4188.8 * 1.5e8), 1.0 / 3.0), 1.0e-6, 20.0e-6);
	return 1.5 * water / mix(1000.0 * r_liq, 917.0 * 30e-6, ice);
}

// Pile of plates: the drier sheets' extra dew point depression (wave_plate_depression() on the CPU), read at each
// sample (wc_wave_depression is read once a coarse step).
float wc_plate_dep(vec3 p) {
	if (cloud_mid_cover <= 0.001) {
		return 0.0;
	}
	float stack = smoothstep(0.05, 0.35, wc_value_noise(p.xz / 9000.0 + vec2(3.1, 7.7)));
	if (stack <= 0.0) {
		return 0.0;
	}
	float d = (p.y - cloud_mid_height) / (0.75 * cloud_mid_thickness + 150.0);
	float sheets = 0.5 + 0.5 * sin(6.2831853 * ((p.y - cloud_mid_height) / 220.0 + 0.15 * wc_value_noise(p.xz / 15000.0) + 0.7 * wc_value_noise(p.xz / 3000.0 + vec2(8.3, 2.9))));
	return stack * exp(-d * d) * mix(-0.8, 5.0, smoothstep(0.35, 0.65, sheets));
}

// The lift left after the plates: the dry sheets' gaps close where the lift is large (inside the lens the plates merge,
// as wave_plate_x() on the CPU), so the plates show at the lens's edges and no level cut rings its middle.
float wc_plate_x(float x0, vec3 p, float eta) {
	float pd = wc_plate_dep(p - vec3(0.0, eta, 0.0)); // at the air's upstream height (wave_extinction_at() on the CPU)
	pd = pd > 0.0 ? pd * (1.0 - smoothstep(900.0, 2000.0, x0)) : pd;
	return x0 - 125.0 * pd;
}

// p_layers.x >= 0: the layers' moisture already read nearby (wc_wave_layers(); the sun and sky probes reuse the step's,
// as the layers vary over kilometres). The dew point depression is read at the air's upstream height, p.y - eta:
// in Long's model the streamlines carry the upstream air's properties, so the moist layer is lifted with the wave
// and the lens ends where its top and bottom do (wave_extinction_at() on the CPU).
float wc_wave_extinction_l(vec3 p, float p_jitter, vec2 p_layers, out float r_lift) {
	r_lift = 0.0;
	bool in_a = cloud_wave_slab.y > cloud_wave_slab.x && p.y >= cloud_wave_slab.x && p.y <= cloud_wave_slab.y;
	bool in_b = cloud_wave_slab.w > cloud_wave_slab.z && p.y >= cloud_wave_slab.z && p.y <= cloud_wave_slab.w;
	if (!in_a && !in_b) {
		return 0.0;
	}
	float eta = wc_wave_eta(p);
	if (eta <= 0.0) {
		return 0.0;
	}
	vec2 l = p_layers.x >= 0.0 ? p_layers : wc_wave_layers(p.xz);
	float x = wc_plate_x(eta - 125.0 * wc_wave_depression_l(p.y - eta, l), p, eta) + p_jitter;
	if (x <= 0.0) {
		return 0.0;
	}
	r_lift = x;
	return wc_wave_sigma(p, eta, x);
}

float wc_wave_extinction(vec3 p, float p_jitter, out float r_lift) {
	return wc_wave_extinction_l(p, p_jitter, vec2(-1.0), r_lift);
}

// Extinction (1/m) at p. p_detail erodes the edges with the detail noise (Nubis); the shadow bake
// and the CPU leave it out. p_step is the march's step (m): the noise is read at that scale.
// r_profile: the cloud's depth there before erosion, 0 at its edge to 1 at its core (Nubis Cubed's
// dimensional profile), which the lighting reads for dark edges, the inner glow and the ambient shell.
// Cumulus as single clouds (cells_at() on the CPU, which explains it).
// How much of the cover over xz a cumulus-type storm raises (cumulus_storm_share() on the CPU).
float wc_cumulus_storm_share(vec2 xz) {
	float c = 0.0;
	for (int i = 0; i < min(cloud_storm_count, 8); i++) {
		if (cloud_storm_type[i] >= 0.85) {
			continue;
		}
		vec4 s = cloud_storms[i];
		vec2 d = xz - s.xy;
		c = max(c, min(exp(-dot(d, d) / (s.z * s.z) / (1.6 * 1.6)) * 4.0, 1.0));
	}
	return c;
}

// The lowest and highest base the cells within p_reach of xz sit on (base_range() on the CPU).
vec2 wc_base_range(vec2 xz, float p_base, float p_reach) {
	vec2 r = vec2(min(p_base, cloud_base_height), max(p_base, cloud_base_height));
	for (int i = 0; i < min(cloud_storm_count, 8); i++) {
		if (cloud_storm_base[i] <= 0.0) {
			continue;
		}
		vec4 s = cloud_storms[i];
		if (length(xz - s.xy) - p_reach < 3.7 * s.z) {
			r = vec2(min(r.x, cloud_storm_base[i]), max(r.y, cloud_storm_base[i]));
		}
	}
	return r;
}

// The cloud type over xz as wc_cover_type() raises it, each storm's falloff moved p_reach out (type_at() on the CPU).
float wc_type_at(vec2 xz, float p_reach) {
	float t = cloud_type;
	for (int i = 0; i < min(cloud_storm_count, 8); i++) {
		vec4 s = cloud_storms[i];
		float d = max(length(xz - s.xy) - p_reach, 0.0);
		t = max(t, cloud_storm_type[i] * exp(-(d * d) / (s.z * s.z) / (1.6 * 1.6)) * s.w);
	}
	float lake = wc_lake_effect(xz);
	return lake > 0.0 ? max(t, 0.75 * lake) : t;
}

// A cell's current cloud (cells_at() on the CPU): its age in its cycle and the cell its draw is hashed from.
void wc_cell_draw(int cx, int cz, float p_evolve, out float r_age, out int r_sx, out int r_sz) {
	r_age = 0.5;
	r_sx = cx;
	r_sz = cz;
	if (p_evolve >= 0.0) {
		float ph = p_evolve * mix(0.8, 1.25, wc_hash2(cx + 911, cz - 37)) + wc_hash2(cx - 511, cz + 263);
		float kc = floor(ph);
		r_age = ph - kc;
		r_sx = cx + 7349 * int(kc);
		r_sz = cz - 3203 * int(kc);
	}
}

int wc_cell_mask(vec2 q) {
	if (cloud_cell_mask_info.w < 0.5) {
		return 511;
	}
	vec2 m = (q - cloud_cell_mask_info.xy) / cloud_cell_mask_info.z;
	if (any(lessThan(m, vec2(0.0))) || any(greaterThanEqual(m, vec2(1.0)))) {
		return 511;
	}
	vec4 t = texelFetch(cloud_cell_mask, ivec2(m * vec2(textureSize(cloud_cell_mask, 0))), 0);
	if (abs(t.g - mod(cloud_cell_mask_info.x, 512.0) - 1.0) > 0.25 || abs(t.b - mod(cloud_cell_mask_info.y, 512.0) - 1.0) > 0.25) {
		return 511;
	}
	return int(t.r + 0.5);
}

// One cell's draw (wc_cells, cells_at() on the CPU): a: the cloud's middle from the cell's corner, its size, draw; b: age,
// the height and sag hashes; l: the frame offset hashes.
void wc_cell_params(int cx, int cz, float p_evolve, out vec4 r_a, out vec3 r_b, out vec2 r_l, out int r_sx, out int r_sz) {
	float age;
	wc_cell_draw(cx, cz, p_evolve, age, r_sx, r_sz);
	int sx = r_sx;
	int sz = r_sz;
	r_a = vec4(0.15 + 0.7 * wc_hash2(sx, sz + 3571), 0.15 + 0.7 * wc_hash2(sx - 2713, sz), pow(wc_hash2(sx + 1237, sz + 9109), 1.8), wc_hash2(sx + 7919, sz - 4241));
	r_b = vec3(age, wc_hash2(sx + 5, sz + 11), wc_hash2(sx + 71, sz - 19));
	r_l = vec2(wc_hash2(sx + 17, sz + 29), wc_hash2(sx + 43, sz + 71));
}

// Bump b of a cell's cloud: its offset from the middle in radii (x, z), its radius in radii, its height in the cloud.
vec4 wc_cell_bump(int sx, int sz, int b) {
	float a = TAU * wc_hash2(sx + 31 * b, sz + 577);
	float off = 0.3 * wc_hash2(sx - 97 * b, sz + 1499);
	return vec4(cos(a) * off, sin(a) * off, 0.45 + 0.15 * wc_hash2(sx + 401 * b, sz - 733), mix(0.5, 0.75, wc_hash2(sx - 61 * b, sz - 3331)));
}

// The cell table's texel for cell (cx, cz), if the table holds it for this frame's evolve: column k of 7.
bool wc_cell_table_at(int cx, int cz, out ivec2 r_t) {
	r_t = ivec2(0);
	if (!cloud_cell_table_on || cloud_cell_table_info.z < 0.5 || cloud_cell_table_info.w != cloud_evolve) {
		return false;
	}
	ivec2 m = ivec2(cx, cz) - ivec2(cloud_cell_table_info.xy);
	int n = int(cloud_cell_table_info.z);
	if (m.x < 0 || m.y < 0 || m.x >= n || m.y >= n) {
		return false;
	}
	r_t = ivec2(m.x * 7, m.y);
	return true;
}

float wc_cells(vec3 p, float b0, vec2 ct, float p_warp, out float r_hh, out vec4 r_local, out float r_decay) {
	r_hh = 0.0;
	r_decay = 0.0;
	r_local = vec4(0.0, 0.0, 0.0, 1.0);
	vec2 q = (wc_stretch(p.xz) - cloud_drift) / cloud_cell_size;
	ivec2 g = ivec2(floor(q));
	float top = wc_top_height(ct.y);
	float present = ct.x * (cloud_evolve >= 0.0 ? 2.9 : 2.2);
	float grow = mix(1.0, 1.3, smoothstep(0.3, 0.7, ct.x));
	bool varied = cloud_storm_count > 0 || cloud_lake.x > 0.0;
	float best = 0.0;
	int reach = wc_cell_mask(q);
	if (reach == 0) {
		return 0.0;
	}
	[[dont_unroll]] for (int j = -1; j <= 1; j++) {
		[[dont_unroll]] for (int i = -1; i <= 1; i++) {
			if ((reach & (1 << ((j + 1) * 3 + i + 1))) == 0) {
				continue;
			}
			// A cell's cloud has its middle 0.15-0.85 into the cell and reaches at most 0.95 cells: a neighbour whose
			// middles all lie further than that from the sample cannot hold it, so it is passed before any hash.
			vec2 fq = q - vec2(g) - vec2(float(i), float(j));
			vec2 dbox = max(max(vec2(0.15) - fq, fq - vec2(0.85)), vec2(0.0));
			if (cloud_cell_prune && dot(dbox, dbox) >= 0.9025) {
				continue;
			}
			int cx = g.x + i;
			int cz = g.y + j;
			// Each cloud's life (cells_at() on the CPU): its own clock, a cycle each cloud lifetime give or take a
			// fifth, offset per cell; each cycle draws a new cloud (position, size, presence) from the cell. From the
			// cell table where it holds this cell (the same draw, baked once a frame), else drawn here.
			ivec2 tt;
			bool tab = wc_cell_table_at(cx, cz, tt);
			vec4 ca;
			vec3 cb3;
			vec2 cl;
			int sx = 0;
			int sz = 0;
			if (tab) {
				ca = texelFetch(cloud_cell_table, tt, 0);
				cb3 = texelFetch(cloud_cell_table, tt + ivec2(1, 0), 0).xyz;
				cl = texelFetch(cloud_cell_table, tt + ivec2(2, 0), 0).xy;
			} else {
				wc_cell_params(cx, cz, cloud_evolve, ca, cb3, cl, sx, sz);
			}
			float age = cb3.x;
			// Present where the cover (read here, not at the cloud's centre) beats the cell's own draw, fading over a
			// margin: the cloud shrinks toward thinner cover instead of being cut off by a wall where it crosses it.
			// Sparse skies read the cover at the cell's middle (cells_at() on the CPU): no blocky outlines.
			float draw = ca.w;
			// The cloud's outline at its widest (keep 1) first: a sample outside it is outside the cloud whatever the
			// cover, so the cover at the cell's middle below (8 noise octaves) is read only for the cell it can fall in.
			vec2 centre = vec2(float(cx), float(cz)) + ca.xy;
			float size = ca.z;
			float r_max = min((0.2 + 0.55 * size) * grow, 0.95) * mix(0.7, 1.0, smoothstep(0.0, 0.2, age));
			float dq_c = length(q - centre);
			if (dq_c >= r_max) {
				continue;
			}
			float pres = present;
			float lowc = 1.0 - smoothstep(0.2, 0.3, ct.x);
			if (lowc > 0.0 && present > draw - 0.15) {
				vec2 cc = (vec2(float(cx), float(cz)) + 0.5) * cloud_cell_size + cloud_drift;
				float cov_c = tab ? texelFetch(cloud_cell_table, tt + ivec2(2, 0), 0).z : wc_cover_type(cc).x;
				pres = mix(present, cov_c * (cloud_evolve >= 0.0 ? 2.9 : 2.2), lowc);
			}
			float keep = clamp((pres - draw) * 4.0, 0.0, 1.0);
			if (keep <= 0.0) {
				continue;
			}
			float r = r_max * mix(0.6, 1.0, keep);
			float u = dq_c / r;
			if (u >= 1.0) {
				continue;
			}
			// The cloud's type read at its middle (cells_at() on the CPU): one height for the whole cloud.
			// And its base (a ridge cumulus or a storm sets its own): one base, one height for the whole cloud.
			float ty = ct.y;
			float top_c = top;
			float bc = b0;
			if (varied) {
				vec2 cc = (vec2(float(cx), float(cz)) + 0.5) * cloud_cell_size + cloud_drift;
				vec2 tb = tab ? texelFetch(cloud_cell_table, tt + ivec2(3, 0), 0).xy : vec2(wc_type_at(cc, 0.0), cloud_storm_count > 0 ? wc_base_at(cc) : b0);
				ty = tb.x;
				top_c = wc_top_height(ty);
				bc = cloud_storm_count > 0 ? tb.y : b0;
			}
			float hgt = min(top_c, mix(0.3, 1.0, smoothstep(0.0, 0.3, age)) * 2.0 * r * cloud_cell_size * mix(0.3, 1.1, smoothstep(0.2, 0.9, ty)) * mix(0.75, 1.25, cb3.y));
			float sag = min(0.05 * hgt, 40.0) * mix(0.4, 1.0, cb3.z) * (1.0 - u * u) / hgt; // BASE_SAG, cells_at() on the CPU
			float hh = (p.y - bc) / hgt / (1.0 + sag) + sag / (1.0 + sag);
			if (hh <= 0.0 || hh >= 1.0) {
				continue;
			}
			float k = (hh - 0.45) / 0.55;
			float rr = hh < 0.45 ? 1.0 : sqrt(max(1.0 - k * k, 0.0));
			rr *= mix(0.85, 1.0, smoothstep(0.0, 0.12, hh));
			float env = (rr - u * p_warp) / 0.6;
			// Born thin, then dissolving: the outline shrinks into the noise from the edges in.
			float decay = smoothstep(0.75, 1.0, age);
			float born = smoothstep(0.0, 0.08, age);
			float base_soft = smoothstep(0.0, 0.07, hh);
			// The bumps below only raise env, each at most to 1 / 0.6 (its middle): a cloud that cannot beat the best so
			// far even with them, or that is already past the clamp at 1 without them, skips them (cloud_cell_bound;
			// exact, the same env either way).
			bool bumps = true;
			if (cloud_cell_bound) {
				float env_max = clamp((max(env, 1.0 / 0.6) * born - 1.2 * decay) * keep, 0.0, 1.0) * base_soft;
				if (env_max <= best) {
					continue;
				}
				bumps = (env * born - 1.2 * decay) * keep < 1.0;
			}
			for (int b = 0; bumps && b < 3; b++) {
				vec4 bm = tab ? texelFetch(cloud_cell_table, tt + ivec2(4 + b, 0), 0) : wc_cell_bump(sx, sz, b);
				vec2 cb = centre + bm.xy * r;
				float rb = r * bm.z;
				float yb = bm.w;
				float vb = 0.3 * rb / r + 0.1;
				vec2 dq = (q - cb) / rb;
				float dy = (hh - yb) / vb;
				float d = sqrt(dot(dq, dq) + dy * dy);
				env = max(env, (1.0 - d * p_warp) / 0.6);
			}
			env = clamp((env * born - 1.2 * decay) * keep, 0.0, 1.0) * base_soft; // the sagged base's softness; keep: cells_at()
			if (env > best) {
				r_decay = decay;
				best = env;
				r_hh = hh;
				// The cloud's own frame, its radius 1 across: turrets scale with the cloud. Offset by cell.
				r_local = vec4(vec3((q - centre).x / r, (p.y - bc) / (r * cloud_cell_size), (q - centre).y / r) + vec3(cl.x, 0.0, cl.y) * 7.0, r * cloud_cell_size);
			}
		}
	}
	return best;
}

// Where wc_clear_air() can answer: single clouds and decks only, with their cells from the mask and the table.
bool wc_clear_air_known() {
	return cloud_storm_count == 0 && cloud_lake.x <= 0.0 && cloud_scud <= 0.0 && cloud_effector_count == 0 && cloud_cell_mask_info.w >= 0.5 && cloud_cell_table_on && cloud_cell_table_info.z >= 0.5 && cloud_cell_table_info.w == cloud_evolve;
}

// True only where wc_extinction_p() returns zero before its noise: p is over or under the layer, or outside the outline of
// every cell's cloud (wc_cells()'s own tests, in its order) where the cover has no deck. A fraction of the density's code, for
// the march's steps through clear air. False says nothing.
bool wc_clear_air(vec3 p) {
	vec2 nm;
	if (!wc_cover_map(p.xz, nm)) {
		return false;
	}
	vec2 ct = vec2(wc_cover_of(nm), cloud_type);
	if (ct.x <= 0.001) {
		return true;
	}
	float top = wc_top_height(ct.y);
	if (p.y <= cloud_base_height - 40.0 || p.y >= cloud_base_height + top) {
		return true;
	}
	if (ct.x > mix(0.55, 0.15, 1.0 - smoothstep(0.22, 0.36, ct.y))) {
		return false;
	}
	float zs = max(p.y - cloud_base_height, 0.0) / max(cloud_thickness, 1.0);
	p.xz -= cloud_shear * min(zs * zs, 9.0);
	vec2 q = (wc_stretch(p.xz) - cloud_drift) / cloud_cell_size;
	ivec2 g = ivec2(floor(q));
	int reach = wc_cell_mask(q);
	float present = ct.x * (cloud_evolve >= 0.0 ? 2.9 : 2.2);
	float grow = mix(1.0, 1.3, smoothstep(0.3, 0.7, ct.x));
	float lowc = 1.0 - smoothstep(0.2, 0.3, ct.x);
	[[dont_unroll]] for (int k = 0; k < 9 && reach >> k != 0; k++) {
		if ((reach & (1 << k)) == 0) {
			continue;
		}
		ivec2 c = g + ivec2(k % 3 - 1, k / 3 - 1);
		ivec2 tt;
		if (!wc_cell_table_at(c.x, c.y, tt)) {
			return false;
		}
		vec4 ca = texelFetch(cloud_cell_table, tt, 0);
		vec3 cb = texelFetch(cloud_cell_table, tt + ivec2(1, 0), 0).xyz;
		float r = min((0.2 + 0.55 * ca.z) * grow, 0.95) * mix(0.7, 1.0, smoothstep(0.0, 0.2, cb.x));
		float dq = length(q - vec2(c) - ca.xy);
		if (dq >= r) {
			continue;
		}
		float pres = lowc > 0.0 ? max(present, mix(present, texelFetch(cloud_cell_table, tt + ivec2(2, 0), 0).z * (cloud_evolve >= 0.0 ? 2.9 : 2.2), lowc)) : present;
		float keep = clamp((pres - ca.w) * 4.0, 0.0, 1.0);
		r *= mix(0.6, 1.0, keep);
		// A little wider and higher than wc_cells()'s, so that rounding never makes clear air of a cloud's edge.
		float hgt = min(top, mix(0.3, 1.0, smoothstep(0.0, 0.3, cb.x)) * 2.0 * r * cloud_cell_size * mix(0.3, 1.1, smoothstep(0.2, 0.9, ct.y)) * mix(0.75, 1.25, cb.y));
		if (keep > 0.0 && dq < r * 1.001 && p.y - cloud_base_height < hgt * 1.001) {
			return false;
		}
	}
	return true;
}

// Cumulus fractus at p under the base p_b0 (scud_at() on the CPU). The rags' own noise is read first: where it leaves
// clear air whatever hangs above, the search for that cloud is skipped, and so it is under a closed deck, which counts
// in full by itself. The same value either way.
float wc_scud(vec3 p, float p_b0, vec2 ct, float p_step) {
	float dz = p_b0 - p.y;
	if (cloud_scud <= 0.0 || dz <= 20.0 || dz >= 450.0) {
		return 0.0;
	}
	float fn = wc_shape(vec3(8.0 * (p.xz - cloud_drift) + cloud_drift, 8.0 * p.y).xzy, p_step * 8.0);
	float v = smoothstep(20.0, 120.0, dz + 100.0 * (fn - 0.5)) * (1.0 - smoothstep(150.0, 450.0, dz + 200.0 * (fn - 0.5)));
	if (fn <= 0.45 || v <= 0.0) {
		return 0.0;
	}
	float under = smoothstep(0.6, 0.9, ct.x);
	if (under < 1.0) {
		float hc;
		vec4 loc;
		float decay;
		under = max(smoothstep(0.0, 0.6, wc_cells(vec3(p.x, p_b0 + 60.0, p.z), p_b0, ct, 1.0, hc, loc, decay)), under);
	}
	return under > 0.0 ? 0.5 * cloud_scud * v * smoothstep(0.45, 0.8, fn - 0.2 * (1.0 - under)) : 0.0;
}

// Where the detail is read for p at p_h of its cloud's layer, warped by its own coarse billows (r_warp).
vec3 wc_detail_at(vec3 p, float p_h, float p_soft, float p_lod, out vec2 r_warp) {
	vec2 sxz = wc_rotate(wc_stretch(p.xz) - cloud_drift); // the detail drawn out along a strong wind too (wind-torn streaks)
	vec3 qd = vec3(sxz.x, p.y, sxz.y) / cloud_shape_scale * 8.0 - vec3(0.0, cloud_churn.z, 0.0);
	// Warped by the detail's own coarse billows at a quarter of its frequency (domain warping), so the edge
	// tears into swirls at the scale of the cloud as well as within the texture's own curl.
	r_warp = vec2(textureLod(cloud_detail, qd * 0.25 + vec3(0.31, 0.17, 0.73), p_lod).b, textureLod(cloud_detail, qd * 0.25 + vec3(0.59, 0.41, 0.11), p_lod).b) - 0.5;
	// Cumulus far less (a quarter): their edges are crisp billows (Nubis Cubed's billowy cumulus); the full warp drew
	// the billows out into strands, a furry cotton-wool rim. Stratiform and dissolving cloud keep it.
	return qd + vec3(r_warp.x, 0.25 * (r_warp.x + r_warp.y), r_warp.y) * mix(1.2, 0.6, clamp(p_h * 2.0, 0.0, 1.0)) * mix(1.0, cloud_cumulus_warp, p_soft);
}

// wc_extinction_p() of a rag alone (p_scud its shape, at p_h below 0): what is left of the cloud's erosion under every
// base. Rain takes most of a ray's short steps through rags that the erosion then removes, so they must be cheap.
float wc_rag_extinction(vec3 p, vec2 ct, float p_scud, float p_h, bool p_detail, float p_step, out float r_profile) {
	float shape = p_scud;
	r_profile = shape;
	if (p_detail) {
		float cu = smoothstep(0.2, 0.8, ct.y);
		float texel = cloud_shape_scale / 128.0;
		vec2 warp;
		vec3 qd = wc_detail_at(p, p_h, cu, max(log2(p_step / texel), 0.0), warp);
		vec4 dn = textureLod(cloud_detail, qd, max(log2(p_step / (texel * 0.125)), 0.0));
		float wispy = mix(dn.g, dn.r, r_profile);
		float billowy = 1.0 - mix(dn.b, dn.a, pow(r_profile, 0.25));
		float billow = clamp(p_h * 4.0 + 0.35 * cu, 0.0, 1.0) * mix(0.6, 1.0, cu);
		float e = cloud_detail_strength * mix(0.45 * wispy, 0.4 * billowy, billow);
		shape = clamp((shape - e) / (1.0 - e), 0.0, 1.0);
		shape = pow(shape, mix(cloud_edge_sharpness, 1.0, r_profile));
	}
	return shape * mix(0.4, 1.0, ct.x) * mix(0.04, 0.1, ct.y) * cloud_density;
}

float wc_extinction_p(vec3 p, vec2 ct, bool p_detail, float p_step, out float r_profile) {
	r_profile = 0.0;
	vec3 p_unsheared = p;
	// The anvil reaches past the low cover round the core (extinction_at() on the CPU).
	if (ct.x <= 0.001 && (cloud_effector_count == 0 || wc_effector(p) <= 0.0) && (cloud_storm_deep_count == 0 || wc_storm_column(p.xz) <= 0.0)) {
		return 0.0;
	}
	float b0 = wc_base_at(p.xz);
	// Under a storm's anvil the column reaches the storm's height, for its body only: the single cells there keep
	// their own type's height (raising the type made them a crowd of congestus as tall as the tower).
	float tcol = cloud_storm_deep_count > 0 ? max(ct.y, wc_storm_column(p.xz)) : ct.y;
	float scud_share = cloud_scud; // State::scud
	// BASE_SAG: a cumulus' base sags below b0 (wc_cells); SCUD_DEPTH: its fractus hang further in humid air.
	// The cells take the type at their middles (wc_cells): bound by the highest type within their reach.
	float tcell = cloud_storm_count > 0 || cloud_lake.x > 0.0 ? max(ct.y, wc_type_at(p.xz, 3.0 * cloud_cell_size)) : ct.y;
	vec2 br = cloud_storm_count > 0 ? wc_base_range(p.xz, b0, 3.0 * cloud_cell_size) : vec2(b0);
	if (p.y <= br.x - (scud_share > 0.0 ? 450.0 : 40.0) || p.y >= br.y + wc_top_height(max(tcol, tcell))) {
		return 0.0;
	}
	// Under every base and its sag (BASE_SAG), with no storm's body and no effector, there is fractus or nothing: the
	// single clouds and the deck are zero there. So its noise alone settles the clear air between the rags, most of the
	// 450 m that rain adds to the layer, before the cells and the shape noise are read.
	float scud = wc_scud(p, b0, ct, p_step);
	float h = min((p.y - b0) / wc_top_height(ct.y), 1.0);
	if (cloud_storm_deep_count == 0 && cloud_effector_count == 0 && p.y < br.x - 40.0) {
		return scud > 0.0 ? wc_rag_extinction(p, ct, scud, h, p_detail, p_step, r_profile) : 0.0;
	}
	float own = step(p.y, b0 + wc_top_height(ct.y)); // inside the cells' own layer
	float cu = smoothstep(0.2, 0.8, ct.y);
	// The tops dome through the coverage remap (the noise must be higher to reach further up); the base is
	// applied after it, so cumulus sit on a flat condensation level instead of rounding off underneath as
	// they did with the whole profile inside the remap (Schneider 2015's height gradient).
	// Broken cloud domes over more of its height whatever its type (dome in extinction_at on the CPU): a
	// narrow band at the top cut the few clouds of a fair sky into flat-topped blocks. Only a deck keeps
	// the stratus' flat top.
	float round_top = mix(0.6, mix(0.15, 0.6, cu), smoothstep(0.35, 0.75, ct.x));
	float dome = 1.0 - smoothstep(1.0 - round_top, 1.0, h);
	float base = smoothstep(0.0, mix(0.2, 0.03, cu), h);
	float texel = cloud_shape_scale / 128.0;
	// Wind shear: the tissue higher up was carried further downwind (and veered) while it rose, so the
	// tower leans and its top streams out (Schneider 2015's cloud top offset), squared in height so the
	// base stays upright. The cover stays read at the column's base.
	float zs = max(p.y - b0, 0.0) / max(cloud_thickness, 1.0);
	p.xz -= cloud_shear * min(zs * zs, 9.0);
	// Single clouds carved by the shape noise; a deck is the continuous noise's (extinction_at on the CPU).
	float hc;
	vec4 loc;
	float decay;
	float env = wc_cells(p, b0, ct, 1.0, hc, loc, decay);
	float eff = cloud_effector_count > 0 ? wc_effector(p_unsheared) : 0.0;
	env = clamp(env + 1.5 * max(eff, 0.0), 0.0, 1.0);
	// Clear air between the single clouds: no cell here, no storm (its body, shelf and shell), no deck (the cover under
	// the deck's threshold for this type, where its smoothstep below is zero) and no fractus at this height. Every term
	// below is zero then, so the shape noise and the rest are not read: Schneider 2015's cheap sample, taken one step
	// earlier. Most samples of a fair-weather sky fall here, and the shape read cost most of each one.
	if (env <= 0.0 && cloud_storm_deep_count == 0 && ct.x <= mix(0.55, 0.15, 1.0 - smoothstep(0.22, 0.36, ct.y)) && (scud_share <= 0.0 || b0 - p.y <= 20.0 || b0 - p.y >= 450.0)) {
		return 0.0;
	}
	// Flat bases on one condensation level: below a cloud's lowest stretch (120 m) the noise and the turrets are
	// read at its top, so the outline drops straight to the base instead of rounding up into floating puffs.
	// Measured from the cloud's own base (wc_cells reads it at the cloud's middle, loc.y its height over it).
	float bc = loc.w > 1.0 ? p.y - loc.y * loc.w : b0; // loc.w: the cloud's radius, 1 where no cloud was found
	float y_lift = max(bc + 70.0 - p.y, 0.0);
	float n = wc_shape(p + vec3(0.0, y_lift, 0.0), p_step);
	loc.y += y_lift / loc.w;
	hc = mix(h, hc, step(0.001, env));
	if (env > 0.0) {
		// Turrets: billows in the cloud's own frame (about four across it, finer octaves inside) cut into the envelope,
		// fully over its upper half and less down its sides, so the top is a cluster of rounded crests (cauliflower,
		// Neyret 1997's rising thermals) and the walls bulge. Cut into the envelope, before the coverage remap, they
		// move the outline; as an erosion after it they only roughened the skin of one round dome. The base stays flat.
		float lobes = textureLod(cloud_detail, loc.xyz * 0.4, max(log2(p_step / loc.w * 0.4 * 128.0), 0.0)).b;
		env = max(env - cloud_turret_strength * (1.0 - lobes) * mix(0.4, 1.0, smoothstep(0.15, 0.6, hc)) * smoothstep(0.0, 0.25, hc), 0.0);
	}
	float near_body = 0.0;
	float thin = 1.0;
	float shell = 0.0;
	float body = cloud_storm_deep_count > 0 ? wc_storm_body(p_unsheared, b0, n, p_step, near_body, thin, shell) : 0.0; // storm_body_at() on the CPU
	float lay = 1.0 - smoothstep(0.22, 0.36, ct.y); // layered_share() on the CPU
	float cells = max(n - (1.0 - env), 0.0) / max(env, 0.001) * (1.0 - lay); // base softness in env (wc_cells), each cloud's height its own
	float sc = wc_sc_share(ct.y);
	float cell = 1.0; // rounded heaps, as on the CPU
	if (sc > 0.0) {
		float cv = clamp(wc_sc_cells(p.xz) + 0.5 * (n - 0.5), 0.0, 1.0);
		float ht = 0.25 + 0.75 * cv;
		float lift = 0.15 * (1.0 - cv);
		cell = mix(1.0, (1.0 - smoothstep(0.5 * ht, ht, h)) * smoothstep(lift, lift + 0.08, h) * (0.5 + 0.7 * cv), sc);
	}
	float nd = lay > 0.0 ? mix(n, (0.5 + 0.5 * n) * cell, lay) : n;
	// Not under a ridge cumulus or a shower: the cover it raises is its cumulus' (cumulus_storm_share() on the CPU).
	float deck = own * max(nd * dome - (1.0 - ct.x), 0.0) / max(ct.x, 0.001) * base * smoothstep(mix(0.55, 0.15, lay), mix(0.85, 0.45, lay), ct.x) * (1.0 - wc_cumulus_storm_share(p.xz));
	deck = sc > 0.0 ? mix(deck, 3.0 * deck / (1.0 + 2.0 * deck), sc) : deck; // dense cell middles, saturating smoothly, as on the CPU
	// The shelf: a solid wedge from its lowered base up past the storm's base (shelf_drop() + 400 m), smooth under,
	// its upper face the noise's (extinction_at() on the CPU).
	float shelf = 0.0;
	float shelf_top = 0.0;
	float shelf_arc = 0.0;
	for (int i = 0; i < min(cloud_storm_deep_count, 8); i++) {
		float dr = wc_shelf_drop(i, p_unsheared.xz);
		if (dr > shelf_top) {
			shelf_top = dr;
			shelf = dr / 450.0;
			vec2 sd = p_unsheared.xz - cloud_storms[i].xy;
			shelf_arc = smoothstep(0.45, 0.85, dot(sd, cloud_storm_dir) / max(length(sd), 1.0));
		}
	}
	// A sloping wedge, tapering at the ends of its arc (extinction_at() on the CPU).
	float wedge_top = shelf_top + 80.0;
	float hn = (p.y - b0) / max(wedge_top, 1.0);
	float tiers = mix(0.55, 1.0, smoothstep(0.3, 0.6, fract(hn * 4.0 + 0.15 * n)));
	float wedge = shelf > 0.0 && hn >= 0.0 ? smoothstep(0.0, 0.3, shelf_arc) * smoothstep(0.05, 0.25, shelf / max(shelf_arc, 0.05)) * (1.0 - smoothstep(0.55, 1.0, hn + 0.3 * (n - 0.5))) /* a ragged, softer top (extinction_at() on the CPU): flat and sharp, seen side-on it read as a plate */ * tiers : 0.0;
	// Inside the storm's body (and its shelf) their own outlines rule: single cells there would stand out of
	// them as loose puffs.
	float other = max(max(cells, deck) * (1.0 - max(near_body, shelf)), wedge);
	other = max(other, scud);
	float shape = max(other, body) * (1.0 + min(eff, 0.0));
	bool storm_body = body > other; // its own density (extinction_at() on the CPU)
	// The tower keeps more of its envelope: its lobes are kilometre turrets, and the cumulus erosion at full strength
	// broke it into a heap of small puffs.
	// The shelf is laminar (lifted smoothly along the gust front): its face smooth, shaped by its tiers alone (even a light
	// erosion read as a grain over it at a distance).
	float ero = storm_body && thin >= 1.0 ? 0.45 : (wedge > 0.0 && wedge >= other ? 0.0 : 1.0);
	r_profile = clamp(shape, 0.0, 1.0);
	if (p_detail && shape > 0.0) {
		// Nubis Cubed's up-rez (Schneider, Advances 2023): wisps (Curly-Alligator) low frequency inside and high
		// frequency at the thin edge; billows rounded at the edge and finer toward the core, eroding by one minus the
		// inverted Worley so the feature points stay as bulges (eroding by the Worley itself bored pits into the
		// surface, a cracked cotton look);
		// wispy under the cloud, billowing higher up and in towering cumulus.
		float lod_w = max(log2(p_step / texel), 0.0);
		vec2 warp;
		vec3 qd = wc_detail_at(p, h, cu * (1.0 - decay), lod_w, warp);
		// Small turrets on the turrets: the world-scale coarse billows (cells about 100 to 400 m) erode the upper shell
		// a little more, so the crests cut into the envelope above (wc_cells' frame) carry smaller lobes of their own.
		float lobes = warp.x + 0.5;
		float e_big = 0.35 * cloud_turret_strength * (1.0 - lobes) * smoothstep(0.2, 0.7, hc) * mix(0.5, 1.0, cu);
		e_big *= ero;
		shape = clamp((shape - e_big) / max(1.0 - e_big, 0.05), 0.0, 1.0);
		// A lumpy base (cumulus): the thermals feeding it reach the condensation level unevenly, so its underside
		// undulates by some tens of metres under the coarse billows instead of lying on one plane (one flat plane read
		// from below as a textureless grey lump).
		// Measured from the cloud's own (sagged) base, inside its envelope only: from b0 it missed the sag, the whole
		// underside of a big cumulus, which hangs up to 150 m below b0.
		// Two scales of lumps (the coarse billows, 100 to 400 m, and half that), up to 50 m deep: bases are level to tens of
		// metres (Stull 2017, ch. 6; BASE_SAG). 220 m deep, they rounded every cumulus' underside seen from the side.
		float lobes2 = textureLod(cloud_detail, qd * 0.5 + vec3(0.71, 0.23, 0.47), lod_w).b;
		float lump_dz = hc * wc_top_height(ct.y) - 50.0 * cu * (1.0 - decay) * clamp(1.15 - 0.8 * lobes - 0.5 * lobes2, 0.0, 1.0);
		shape *= storm_body || ero < 0.5 || env <= 0.0 ? 1.0 : smoothstep(0.0, 25.0, lump_dz + 40.0 * (1.0 - cu)); // not the scud under it, nor the shelf
		// Mip by the footprint: an eighth of the shape's tile in 128 texels, so a texel is an eighth of the shape's
		// (2.9 m at the default scale), read at the step's footprint so far billows average instead of aliasing.
		vec4 dn = textureLod(cloud_detail, qd, max(log2(p_step / (texel * 0.125)), 0.0));
		float wispy = mix(dn.g, dn.r, r_profile);
		float billowy = 1.0 - mix(dn.b, dn.a, pow(r_profile, 0.25));
		// A cumulus' base frays only a little (billows from a third of the way in): its wisps there tore the underside into fur.
		float billow = clamp(hc * 4.0 + 0.35 * cu, 0.0, 1.0) * mix(0.6, 1.0, cu);
		// The storm's tower billows all the way down (its updraft's cauliflower skin): the wisps of a fair-weather
		// cloud's base tore its sides into strings.
		billow = storm_body && thin >= 1.0 ? 1.0 : billow;
		// The anvil is ice (cirriform): fibrous, not billowed. Billowed, its underside read from the side as one smooth
		// grey lump.
		billow = storm_body && thin < 1.0 ? 0.0 : billow;
		// A dissolving cloud loses its billows to wisps (evaporating at the edges into the dry air it mixes with).
		billow *= 1.0 - 0.8 * decay;
		float e = cloud_detail_strength * mix(0.45 * wispy, 0.4 * billowy, billow) * (1.0 + 0.6 * decay) * ero;
		shape = clamp((shape - e) / (1.0 - e), 0.0, 1.0);
		// Sharpening (Nubis Cubed): thin density raised so each billow ends in a defined edge instead of a
		// long fade, more where the cloud is thin.
		shape = pow(shape, mix(cloud_edge_sharpness, 1.0, r_profile));
	}
	// Times the cover after the erosion (Schneider 2015; wc_extinction on the CPU). The tower's edge shell added on top,
	// torn by the shape noise into wisps (an optical depth near 1 across it seen edge-on, so it glows against the sun).
	float shell_sigma = shell > 0.0 ? cloud_storm_shell_density * shell * smoothstep(0.25, 0.75, n) : 0.0;
	return (shape * (storm_body ? 0.1 * thin : mix(0.4, 1.0, ct.x) * mix(0.04, 0.1, ct.y)) + shell_sigma) * cloud_density;
}

float wc_extinction(vec3 p, vec2 ct, bool p_detail, float p_step) {
	float profile;
	return wc_extinction_p(p, ct, p_detail, p_step, profile);
}
)";

} // namespace WeatherClouds
