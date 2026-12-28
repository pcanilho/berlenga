/**************************************************************************/
/*  terrain_page_blocks.h                                                 */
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

#pragma once

// The ground pages' block compression on GPUs without BC (phones): ASTC 4x4 for a layer of four channels, EAC RG11 for
// a pair of channels, 16 bytes a block each, encoded in one dispatch a texture as a page is baked
// (docs/ideas/terrain-virtual-texture.md, "Pages on phones").
//
// ASTC (Khronos data format specification 1.3, chapter 23; Nystad et al. 2012): one partition, one weight plane, a 4 x 4
// weight grid, endpoints of 8 bits. A shipped open world compresses its ground pages the same way: two endpoints, no
// partitions (Wang and Jiao, GDC 2025). The endpoints are the ends of the texels along the block's principal axis,
// refined once by least squares for the weights they gave (as stb_dxt and betsy do for BC1).
// - Fourth channel 1 all over the block: RGB endpoints, 8 weight levels.
// - Else RGBA endpoints, 6 weight levels (a trit and a bit each).
// EAC (the same specification, chapter 21): for each of the 16 modifier tables the multipliers that span the block's range, the best
// kept; the values are fitted at 11 bits.
static const char *terrain_page_blocks_glsl = R"(
#[versions]

astc = "#define ASTC";
eac = "";

#[compute]

#version 450

#VERSION_DEFINES

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

layout(set = 0, binding = 0) uniform sampler2D src;
layout(set = 0, binding = 1, rgba32ui) uniform restrict writeonly uimage2D dst;

layout(push_constant, std430) uniform Params {
	uint first; // EAC: the pair's first channel
	uint pad0;
	uint pad1;
	uint pad2;
}
params;

#ifdef ASTC

// p_count bits of p_value from bit p_at of the block (bit 0 the lowest of the first byte).
void put(inout uvec4 r_block, uint p_at, uint p_count, uint p_value) {
	uint w = p_at >> 5u;
	uint s = p_at & 31u;
	r_block[w] |= p_value << s;
	if (s + p_count > 32u) {
		r_block[w + 1u] |= p_value >> (32u - s);
	}
}

// Five trits in 8 bits: the inverse of the specification's integer sequence decoding (section 23.12).
uint pack_trits(uint t0, uint t1, uint t2, uint t3, uint t4) {
	uint c;
	if (t2 == 2u && t1 == 2u) {
		c = 12u | t0;
	} else if (t2 == 2u) {
		c = 3u | (t0 == 2u ? 8u : t0 << 2u) | t1 << 4u;
	} else {
		c = t0 | t1 << 2u | t2 << 4u;
	}
	if (t3 == 2u && t4 == 2u) {
		return (c >> 2u) << 5u | 28u | (c & 3u);
	}
	return t4 == 2u ? (c | 96u | t3 << 7u) : (c | t3 << 5u | t4 << 7u);
}

// The weight levels (of 64), in rising order: 8 (three bits) and 6 (level = trit and bit).
const float LEVELS6[6] = float[](0.0, 12.0 / 64.0, 25.0 / 64.0, 39.0 / 64.0, 52.0 / 64.0, 1.0);
const uint TRIT6[6] = uint[](0u, 1u, 2u, 2u, 1u, 0u);
const uint BIT6[6] = uint[](0u, 0u, 0u, 1u, 1u, 1u);
const float LEVELS8[8] = float[](0.0, 9.0 / 64.0, 18.0 / 64.0, 27.0 / 64.0, 37.0 / 64.0, 46.0 / 64.0, 55.0 / 64.0, 1.0);

uint nearest_level(float p_w, bool p_rgb) {
	if (p_rgb) {
		return uint(clamp(p_w * 7.0 + 0.5, 0.0, 7.0)); // the levels are even within 1/64
	}
	return uint(clamp(p_w * 5.0 + 0.5, 0.0, 5.0));
}

uvec4 encode(vec4 p_t[16]) {
	vec4 mean = vec4(0.0);
	float low_a = 1.0;
	for (int i = 0; i < 16; i++) {
		mean += p_t[i];
		low_a = min(low_a, p_t[i].a);
	}
	mean /= 16.0;
	bool rgb = low_a > 0.998;
	// The principal axis: the covariance's largest eigenvector by power iteration, from its longest row.
	mat4 cov = mat4(0.0);
	for (int i = 0; i < 16; i++) {
		vec4 d = p_t[i] - mean;
		cov += outerProduct(d, d);
	}
	vec4 axis = cov[0];
	for (int i = 1; i < 4; i++) {
		axis = dot(cov[i], cov[i]) > dot(axis, axis) ? cov[i] : axis;
	}
	for (int i = 0; i < 4; i++) {
		axis = cov * (axis / max(max(max(abs(axis.x), abs(axis.y)), max(abs(axis.z), abs(axis.w))), 1e-12));
	}
	float len = length(axis);
	axis = len > 1e-9 ? axis / len : vec4(0.0);
	float lo = 0.0;
	float hi = 0.0;
	for (int i = 0; i < 16; i++) {
		float k = dot(p_t[i] - mean, axis);
		lo = min(lo, k);
		hi = max(hi, k);
	}
	vec4 e0 = clamp(mean + axis * lo, 0.0, 1.0);
	vec4 e1 = clamp(mean + axis * hi, 0.0, 1.0);
	uint level[16];
	uvec4 q0;
	uvec4 q1;
	for (int pass = 0; pass < 2; pass++) {
		q0 = uvec4(e0 * 255.0 + 0.5);
		q1 = uvec4(e1 * 255.0 + 0.5);
		// The second endpoint is the brighter one, or the decoder reads them swapped and blue-contracted.
		if (q1.r + q1.g + q1.b < q0.r + q0.g + q0.b) {
			uvec4 t = q0;
			q0 = q1;
			q1 = t;
		}
		vec4 a = vec4(q0) / 255.0;
		vec4 d = vec4(q1) / 255.0 - a;
		float dd = max(dot(d, d), 1e-9);
		float aa = 0.0;
		float ab = 0.0;
		float bb = 0.0;
		vec4 ta = vec4(0.0);
		vec4 tb = vec4(0.0);
		for (int i = 0; i < 16; i++) {
			level[i] = nearest_level(dot(p_t[i] - a, d) / dd, rgb);
			float w = rgb ? LEVELS8[level[i]] : LEVELS6[level[i]];
			aa += (1.0 - w) * (1.0 - w);
			ab += (1.0 - w) * w;
			bb += w * w;
			ta += p_t[i] * (1.0 - w);
			tb += p_t[i] * w;
		}
		float det = aa * bb - ab * ab;
		if (pass == 1 || det < 1e-4) {
			break;
		}
		e0 = clamp((ta * bb - tb * ab) / det, 0.0, 1.0);
		e1 = clamp((tb * aa - ta * ab) / det, 0.0, 1.0);
	}
	// Block mode: a 4 x 4 grid of 8 (0x53) or 6 (0x43) levels; one partition; endpoint mode 8 (RGB) or 12 (RGBA).
	uvec4 block = uvec4((rgb ? 0x53u : 0x43u) | (rgb ? 8u : 12u) << 13u, 0u, 0u, 0u);
	for (int c = 0; c < (rgb ? 3 : 4); c++) {
		put(block, 17u + 16u * uint(c), 8u, q0[c]);
		put(block, 25u + 16u * uint(c), 8u, q1[c]);
	}
	// The weights run from the block's last bit down.
	uvec4 seq = uvec4(0u);
	if (rgb) {
		for (int i = 0; i < 16; i++) {
			put(seq, uint(i) * 3u, 3u, level[i]);
		}
	} else {
		for (int g = 0; g < 4; g++) {
			uint at = uint(g) * 13u;
			int n = g * 5;
			uint t[5];
			uint b[5];
			for (int j = 0; j < 5; j++) {
				uint l = n + j < 16 ? level[n + j] : 0u;
				t[j] = n + j < 16 ? TRIT6[l] : 0u;
				b[j] = n + j < 16 ? BIT6[l] : 0u;
			}
			uint q = pack_trits(t[0], t[1], t[2], t[3], t[4]);
			put(seq, at, 1u, b[0]);
			put(seq, at + 1u, 2u, q & 3u);
			if (g == 3) {
				break; // the sixteenth weight alone: its bit and the two trit bits that say it
			}
			put(seq, at + 3u, 1u, b[1]);
			put(seq, at + 4u, 2u, (q >> 2u) & 3u);
			put(seq, at + 6u, 1u, b[2]);
			put(seq, at + 7u, 1u, (q >> 4u) & 1u);
			put(seq, at + 8u, 1u, b[3]);
			put(seq, at + 9u, 2u, (q >> 5u) & 3u);
			put(seq, at + 11u, 1u, b[4]);
			put(seq, at + 12u, 1u, q >> 7u);
		}
	}
	block.w |= bitfieldReverse(seq.x);
	block.z |= bitfieldReverse(seq.y);
	return block;
}

void main() {
	ivec2 at = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(at, imageSize(dst)))) {
		return;
	}
	vec4 t[16];
	for (int i = 0; i < 16; i++) {
		t[i] = texelFetch(src, at * 4 + ivec2(i & 3, i >> 2), 0);
	}
	imageStore(dst, at, encode(t));
}

#else

const int TABLES[128] = int[](
		-3, -6, -9, -15, 2, 5, 8, 14,
		-3, -7, -10, -13, 2, 6, 9, 12,
		-2, -5, -8, -13, 1, 4, 7, 12,
		-2, -4, -6, -13, 1, 3, 5, 12,
		-3, -6, -8, -12, 2, 5, 7, 11,
		-3, -7, -9, -11, 2, 6, 8, 10,
		-4, -7, -8, -11, 3, 6, 7, 10,
		-3, -5, -8, -11, 2, 4, 7, 10,
		-2, -6, -8, -10, 1, 5, 7, 9,
		-2, -5, -8, -10, 1, 4, 7, 9,
		-2, -4, -8, -10, 1, 3, 7, 9,
		-2, -5, -7, -10, 1, 4, 6, 9,
		-3, -4, -7, -10, 2, 3, 6, 9,
		-1, -2, -3, -10, 0, 1, 2, 9,
		-4, -6, -8, -9, 3, 5, 7, 8,
		-3, -5, -7, -9, 2, 4, 6, 8);

// One channel's 8 bytes. p_v: the texels in the decoder's 11 bits (0 to 2047), columns first, as EAC orders them.
uvec2 encode(float p_v[16]) {
	float lo = 2047.0;
	float hi = 0.0;
	for (int i = 0; i < 16; i++) {
		lo = min(lo, p_v[i]);
		hi = max(hi, p_v[i]);
	}
	float best = 1e30;
	int best_base = 0;
	int best_mul = 0;
	int best_table = 0;
	for (int c = 0; c < 32; c++) {
		int t = c >> 1;
		// The modifiers' ends are each table's fourth and last.
		float t_lo = float(TABLES[t * 8 + 3]);
		float t_hi = float(TABLES[t * 8 + 7]);
		int mul = clamp(int(floor((hi - lo) / (8.0 * (t_hi - t_lo)))) + (c & 1), 0, 15);
		// A multiplier of 0 steps by single units, the others by 8.
		float unit = mul == 0 ? 1.0 : float(mul) * 8.0;
		int base = clamp(int(floor(((lo + hi) * 0.5 - (t_lo + t_hi) * 0.5 * unit - 4.0) / 8.0 + 0.5)), 0, 255);
		float at = float(base) * 8.0 + 4.0;
		float err = 0.0;
		for (int i = 0; i < 16 && err < best; i++) {
			float e = 1e30;
			for (int m = 0; m < 8; m++) {
				float d = clamp(at + float(TABLES[t * 8 + m]) * unit, 0.0, 2047.0) - p_v[i];
				e = min(e, d * d);
			}
			err += e;
		}
		if (err < best) {
			best = err;
			best_base = base;
			best_mul = mul;
			best_table = t;
		}
	}
	float unit = best_mul == 0 ? 1.0 : float(best_mul) * 8.0;
	float at = float(best_base) * 8.0 + 4.0;
	// Bytes in order: the base, the multiplier and table, then 48 bits of modifier indices, the first texel's highest.
	uint high = uint(best_base) << 24u | uint(best_mul) << 20u | uint(best_table) << 16u;
	uint low = 0u;
	for (int i = 0; i < 16; i++) {
		uint pick = 0u;
		float e = 1e30;
		for (int m = 0; m < 8; m++) {
			float d = abs(clamp(at + float(TABLES[best_table * 8 + m]) * unit, 0.0, 2047.0) - p_v[i]);
			if (d < e) {
				e = d;
				pick = uint(m);
			}
		}
		int shift = 45 - i * 3;
		if (shift >= 32) {
			high |= pick << uint(shift - 32);
		} else {
			low |= pick << uint(shift);
			if (shift > 29) {
				high |= pick >> uint(32 - shift);
			}
		}
	}
	// To the bytes' order in memory.
	uvec2 v = uvec2(high, low);
	return (v >> 24u) | ((v >> 8u) & 0xff00u) | ((v << 8u) & 0xff0000u) | (v << 24u);
}

void main() {
	ivec2 at = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(at, imageSize(dst)))) {
		return;
	}
	float a[16];
	float b[16];
	for (int i = 0; i < 16; i++) {
		vec4 t = texelFetch(src, at * 4 + ivec2(i >> 2, i & 3), 0);
		a[i] = t[params.first] * 2047.0;
		b[i] = t[params.first + 1u] * 2047.0;
	}
	imageStore(dst, at, uvec4(encode(a), encode(b)));
}

#endif
)";
