/**************************************************************************/
/*  wide_float.h                                                          */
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

// Four floats worked on at once ("wide SIMD", one lane a thing, arrays of each number rather than of things: Catto,
// "SIMD Matters", 2024, and "SIMD for Collision", 2026): SSE on x86-64, NEON on arm64, plain floats elsewhere. Every
// operation is one the scalar code has, rounded the same way, so a lane gives what the scalar code gives, whatever its
// neighbours hold.

#include "core/math/math_funcs.h"
#include "core/typedefs.h"

#ifndef WIDE_FLOAT_SCALAR
#if defined(__SSE4_1__) || (defined(_MSC_VER) && defined(_M_X64) && !defined(_M_ARM64EC))
#define WIDE_FLOAT_SSE
#include <smmintrin.h>
#elif defined(__aarch64__) || defined(_M_ARM64)
#define WIDE_FLOAT_NEON
#include <arm_neon.h>
#endif
#endif

struct WideFloat;

// Four 32 bit integers, unsigned where it matters.
struct WideInt {
#if defined(WIDE_FLOAT_SSE)
	__m128i v;
#elif defined(WIDE_FLOAT_NEON)
	uint32x4_t v;
#else
	uint32_t v[4];
#endif

	static _FORCE_INLINE_ WideInt all(uint32_t p_a) { return of(p_a, p_a, p_a, p_a); }
	static _FORCE_INLINE_ WideInt of(uint32_t p_a, uint32_t p_b, uint32_t p_c, uint32_t p_d) {
#if defined(WIDE_FLOAT_SSE)
		return { _mm_setr_epi32(int(p_a), int(p_b), int(p_c), int(p_d)) };
#elif defined(WIDE_FLOAT_NEON)
		const uint32_t a[4] = { p_a, p_b, p_c, p_d };
		return { vld1q_u32(a) };
#else
		return { { p_a, p_b, p_c, p_d } };
#endif
	}

#if defined(WIDE_FLOAT_SSE)
	_FORCE_INLINE_ WideInt operator+(const WideInt &p_o) const { return { _mm_add_epi32(v, p_o.v) }; }
	_FORCE_INLINE_ WideInt operator*(const WideInt &p_o) const { return { _mm_mullo_epi32(v, p_o.v) }; }
	_FORCE_INLINE_ WideInt operator^(const WideInt &p_o) const { return { _mm_xor_si128(v, p_o.v) }; }
	_FORCE_INLINE_ WideInt operator&(const WideInt &p_o) const { return { _mm_and_si128(v, p_o.v) }; }
	template <int N>
	_FORCE_INLINE_ WideInt shift_left() const { return { _mm_slli_epi32(v, N) }; }
	template <int N>
	_FORCE_INLINE_ WideInt shift_right() const { return { _mm_srli_epi32(v, N) }; }
#elif defined(WIDE_FLOAT_NEON)
	_FORCE_INLINE_ WideInt operator+(const WideInt &p_o) const { return { vaddq_u32(v, p_o.v) }; }
	_FORCE_INLINE_ WideInt operator*(const WideInt &p_o) const { return { vmulq_u32(v, p_o.v) }; }
	_FORCE_INLINE_ WideInt operator^(const WideInt &p_o) const { return { veorq_u32(v, p_o.v) }; }
	_FORCE_INLINE_ WideInt operator&(const WideInt &p_o) const { return { vandq_u32(v, p_o.v) }; }
	template <int N>
	_FORCE_INLINE_ WideInt shift_left() const { return { vshlq_n_u32(v, N) }; }
	template <int N>
	_FORCE_INLINE_ WideInt shift_right() const { return { vshrq_n_u32(v, N) }; }
#else
#define WIDE_INT_LANES(m_e) \
	WideInt r; \
	for (int i = 0; i < 4; i++) { \
		r.v[i] = m_e; \
	} \
	return r;
	_FORCE_INLINE_ WideInt operator+(const WideInt &p_o) const { WIDE_INT_LANES(v[i] + p_o.v[i]) }
	_FORCE_INLINE_ WideInt operator*(const WideInt &p_o) const { WIDE_INT_LANES(v[i] * p_o.v[i]) }
	_FORCE_INLINE_ WideInt operator^(const WideInt &p_o) const { WIDE_INT_LANES(v[i] ^ p_o.v[i]) }
	_FORCE_INLINE_ WideInt operator&(const WideInt &p_o) const { WIDE_INT_LANES(v[i] & p_o.v[i]) }
	template <int N>
	_FORCE_INLINE_ WideInt shift_left() const { WIDE_INT_LANES(v[i] << N) }
	template <int N>
	_FORCE_INLINE_ WideInt shift_right() const { WIDE_INT_LANES(v[i] >> N) }
#undef WIDE_INT_LANES
#endif
};

// Which of the four lanes something holds for.
struct WideMask {
#if defined(WIDE_FLOAT_SSE)
	__m128 v;
	_FORCE_INLINE_ WideMask operator&(const WideMask &p_o) const { return { _mm_and_ps(v, p_o.v) }; }
	_FORCE_INLINE_ bool any() const { return _mm_movemask_ps(v) != 0; }
#elif defined(WIDE_FLOAT_NEON)
	uint32x4_t v;
	_FORCE_INLINE_ WideMask operator&(const WideMask &p_o) const { return { vandq_u32(v, p_o.v) }; }
	_FORCE_INLINE_ bool any() const { return vmaxvq_u32(v) != 0; }
#else
	bool v[4];
	_FORCE_INLINE_ WideMask operator&(const WideMask &p_o) const { return { { v[0] && p_o.v[0], v[1] && p_o.v[1], v[2] && p_o.v[2], v[3] && p_o.v[3] } }; }
	_FORCE_INLINE_ bool any() const { return v[0] || v[1] || v[2] || v[3]; }
#endif
};

struct WideFloat {
#if defined(WIDE_FLOAT_SSE)
	__m128 v;
#elif defined(WIDE_FLOAT_NEON)
	float32x4_t v;
#else
	float v[4];
	union Bits {
		float f;
		uint32_t u;
	};
#endif

	static _FORCE_INLINE_ WideFloat all(float p_a) {
#if defined(WIDE_FLOAT_SSE)
		return { _mm_set1_ps(p_a) };
#elif defined(WIDE_FLOAT_NEON)
		return { vdupq_n_f32(p_a) };
#else
		return { { p_a, p_a, p_a, p_a } };
#endif
	}
	static _FORCE_INLINE_ WideFloat load(const float *p_from) {
#if defined(WIDE_FLOAT_SSE)
		return { _mm_loadu_ps(p_from) };
#elif defined(WIDE_FLOAT_NEON)
		return { vld1q_f32(p_from) };
#else
		return { { p_from[0], p_from[1], p_from[2], p_from[3] } };
#endif
	}
	_FORCE_INLINE_ void store(float *r_to) const {
#if defined(WIDE_FLOAT_SSE)
		_mm_storeu_ps(r_to, v);
#elif defined(WIDE_FLOAT_NEON)
		vst1q_f32(r_to, v);
#else
		for (int i = 0; i < 4; i++) {
			r_to[i] = v[i];
		}
#endif
	}
	// Integers under 2^24 as floats, exactly.
	static _FORCE_INLINE_ WideFloat from_int(const WideInt &p_a) {
#if defined(WIDE_FLOAT_SSE)
		return { _mm_cvtepi32_ps(p_a.v) };
#elif defined(WIDE_FLOAT_NEON)
		return { vcvtq_f32_u32(p_a.v) };
#else
		return { { float(p_a.v[0]), float(p_a.v[1]), float(p_a.v[2]), float(p_a.v[3]) } };
#endif
	}

#if defined(WIDE_FLOAT_SSE)
	_FORCE_INLINE_ WideFloat operator+(const WideFloat &p_o) const { return { _mm_add_ps(v, p_o.v) }; }
	_FORCE_INLINE_ WideFloat operator-(const WideFloat &p_o) const { return { _mm_sub_ps(v, p_o.v) }; }
	_FORCE_INLINE_ WideFloat operator*(const WideFloat &p_o) const { return { _mm_mul_ps(v, p_o.v) }; }
	_FORCE_INLINE_ WideFloat operator/(const WideFloat &p_o) const { return { _mm_div_ps(v, p_o.v) }; }
	_FORCE_INLINE_ WideMask operator<(const WideFloat &p_o) const { return { _mm_cmplt_ps(v, p_o.v) }; }
	_FORCE_INLINE_ WideFloat sqrt() const { return { _mm_sqrt_ps(v) }; }
	_FORCE_INLINE_ WideFloat abs() const { return { _mm_andnot_ps(_mm_set1_ps(-0.0f), v) }; }
	_FORCE_INLINE_ WideInt truncated() const { return { _mm_cvttps_epi32(v) }; } // positive and under 2^31
	// p_a where the mask holds, p_b elsewhere.
	static _FORCE_INLINE_ WideFloat select(const WideMask &p_mask, const WideFloat &p_a, const WideFloat &p_b) { return { _mm_blendv_ps(p_b.v, p_a.v, p_mask.v) }; }
	// The value with its sign turned where the highest bit of the integer is set.
	_FORCE_INLINE_ WideFloat flipped(const WideInt &p_sign) const { return { _mm_xor_ps(v, _mm_castsi128_ps(_mm_slli_epi32(_mm_srli_epi32(p_sign.v, 31), 31))) }; }
	_FORCE_INLINE_ WideInt bits() const { return { _mm_castps_si128(v) }; }
	static _FORCE_INLINE_ WideMask set(const WideInt &p_a) { return { _mm_castsi128_ps(_mm_xor_si128(_mm_cmpeq_epi32(p_a.v, _mm_setzero_si128()), _mm_set1_epi32(-1))) }; }
#elif defined(WIDE_FLOAT_NEON)
	_FORCE_INLINE_ WideFloat operator+(const WideFloat &p_o) const { return { vaddq_f32(v, p_o.v) }; }
	_FORCE_INLINE_ WideFloat operator-(const WideFloat &p_o) const { return { vsubq_f32(v, p_o.v) }; }
	_FORCE_INLINE_ WideFloat operator*(const WideFloat &p_o) const { return { vmulq_f32(v, p_o.v) }; }
	_FORCE_INLINE_ WideFloat operator/(const WideFloat &p_o) const { return { vdivq_f32(v, p_o.v) }; }
	_FORCE_INLINE_ WideMask operator<(const WideFloat &p_o) const { return { vcltq_f32(v, p_o.v) }; }
	_FORCE_INLINE_ WideFloat sqrt() const { return { vsqrtq_f32(v) }; }
	_FORCE_INLINE_ WideFloat abs() const { return { vabsq_f32(v) }; }
	_FORCE_INLINE_ WideInt truncated() const { return { vreinterpretq_u32_s32(vcvtq_s32_f32(v)) }; }
	static _FORCE_INLINE_ WideFloat select(const WideMask &p_mask, const WideFloat &p_a, const WideFloat &p_b) { return { vbslq_f32(p_mask.v, p_a.v, p_b.v) }; }
	_FORCE_INLINE_ WideFloat flipped(const WideInt &p_sign) const { return { vreinterpretq_f32_u32(veorq_u32(vreinterpretq_u32_f32(v), vandq_u32(p_sign.v, vdupq_n_u32(0x80000000u)))) }; }
	_FORCE_INLINE_ WideInt bits() const { return { vreinterpretq_u32_f32(v) }; }
	static _FORCE_INLINE_ WideMask set(const WideInt &p_a) { return { vtstq_u32(p_a.v, p_a.v) }; }
#else
#define WIDE_FLOAT_LANES(m_type, m_e) \
	m_type r; \
	for (int i = 0; i < 4; i++) { \
		r.v[i] = m_e; \
	} \
	return r;
	_FORCE_INLINE_ WideFloat operator+(const WideFloat &p_o) const { WIDE_FLOAT_LANES(WideFloat, v[i] + p_o.v[i]) }
	_FORCE_INLINE_ WideFloat operator-(const WideFloat &p_o) const { WIDE_FLOAT_LANES(WideFloat, v[i] - p_o.v[i]) }
	_FORCE_INLINE_ WideFloat operator*(const WideFloat &p_o) const { WIDE_FLOAT_LANES(WideFloat, v[i] * p_o.v[i]) }
	_FORCE_INLINE_ WideFloat operator/(const WideFloat &p_o) const { WIDE_FLOAT_LANES(WideFloat, v[i] / p_o.v[i]) }
	_FORCE_INLINE_ WideMask operator<(const WideFloat &p_o) const { WIDE_FLOAT_LANES(WideMask, v[i] < p_o.v[i]) }
	_FORCE_INLINE_ WideFloat sqrt() const { WIDE_FLOAT_LANES(WideFloat, Math::sqrt(v[i])) }
	_FORCE_INLINE_ WideFloat abs() const { WIDE_FLOAT_LANES(WideFloat, Math::abs(v[i])) }
	_FORCE_INLINE_ WideInt truncated() const { WIDE_FLOAT_LANES(WideInt, v[i] >= 0.0f && v[i] < 2147483648.0f ? uint32_t(v[i]) : 0x80000000u) }
	static _FORCE_INLINE_ WideFloat select(const WideMask &p_mask, const WideFloat &p_a, const WideFloat &p_b){ WIDE_FLOAT_LANES(WideFloat, p_mask.v[i] ? p_a.v[i] : p_b.v[i]) }
	_FORCE_INLINE_ WideFloat flipped(const WideInt &p_sign) const { WIDE_FLOAT_LANES(WideFloat, (p_sign.v[i] >> 31) ? -v[i] : v[i]) }
	_FORCE_INLINE_ WideInt bits() const { WIDE_FLOAT_LANES(WideInt, Bits{ v[i] }.u) }
	static _FORCE_INLINE_ WideMask set(const WideInt &p_a){ WIDE_FLOAT_LANES(WideMask, p_a.v[i] != 0u) }
#undef WIDE_FLOAT_LANES
#endif

	_FORCE_INLINE_ WideFloat operator+(float p_o) const { return *this + all(p_o); }
	_FORCE_INLINE_ WideFloat operator-(float p_o) const { return *this - all(p_o); }
	_FORCE_INLINE_ WideFloat operator*(float p_o) const { return *this * all(p_o); }
	_FORCE_INLINE_ WideFloat operator/(float p_o) const { return *this / all(p_o); }
	_FORCE_INLINE_ WideMask operator<(float p_o) const { return *this < all(p_o); }
	_FORCE_INLINE_ WideMask operator>(const WideFloat &p_o) const { return p_o < *this; }
	_FORCE_INLINE_ WideMask operator>(float p_o) const { return all(p_o) < *this; }

	static _FORCE_INLINE_ WideFloat min(const WideFloat &p_a, const WideFloat &p_b) { return select(p_a < p_b, p_a, p_b); }
	static _FORCE_INLINE_ WideFloat max(const WideFloat &p_a, const WideFloat &p_b) { return select(p_b < p_a, p_a, p_b); }
	// p_a where the mask holds, 0 elsewhere.
	static _FORCE_INLINE_ WideFloat where(const WideMask &p_mask, const WideFloat &p_a) { return select(p_mask, p_a, all(0.0f)); }
	_FORCE_INLINE_ WideMask is_finite() const { return abs() < all(INFINITY); }

	// Sine and cosine together: Moshier's Cephes sinf and cosf (the reduction by pi/4 in three parts, a polynomial for
	// each half), as Pommier's sse_mathfun does four at once. Within 1e-7 of the exact one up to 8192, after which the
	// angle's own rounding is larger.
	_FORCE_INLINE_ void sincos(WideFloat &r_sin, WideFloat &r_cos) const {
		const WideFloat a = abs();
		const WideInt j = ((a * 1.27323954473516f).truncated() + WideInt::all(1)) & WideInt::all(~1u);
		const WideFloat y = from_int(j);
		const WideFloat x = ((a - y * 0.78515625f) - y * 2.4187564849853515625e-4f) - y * 3.77489497744594108e-8f;
		const WideFloat z = x * x;
		const WideFloat c = ((z * 2.443315711809948e-5f - 1.388731625493765e-3f) * z + 4.166664568298827e-2f) * z * z - z * 0.5f + 1.0f;
		const WideFloat s = ((z * -1.9515295891e-4f + 8.3321608736e-3f) * z - 1.6666654611e-1f) * z * x + x;
		const WideMask swap = set(j & WideInt::all(2));
		// Quarters 2 and 3 turn the sine's sign, 1 and 2 the cosine's.
		r_sin = select(swap, c, s).flipped((j & WideInt::all(4)).shift_left<29>() ^ bits());
		r_cos = select(swap, s, c).flipped((j + WideInt::all(2)).shift_left<29>());
	}
};

_FORCE_INLINE_ WideFloat operator*(float p_a, const WideFloat &p_b) {
	return WideFloat::all(p_a) * p_b;
}
_FORCE_INLINE_ WideFloat operator+(float p_a, const WideFloat &p_b) {
	return WideFloat::all(p_a) + p_b;
}
_FORCE_INLINE_ WideFloat operator-(float p_a, const WideFloat &p_b) {
	return WideFloat::all(p_a) - p_b;
}

// Four vectors, a lane each.
struct WideVector3 {
	WideFloat x, y, z;

	_FORCE_INLINE_ WideVector3 operator+(const WideVector3 &p_o) const { return { x + p_o.x, y + p_o.y, z + p_o.z }; }
	_FORCE_INLINE_ WideVector3 operator-(const WideVector3 &p_o) const { return { x - p_o.x, y - p_o.y, z - p_o.z }; }
	_FORCE_INLINE_ WideVector3 operator*(const WideFloat &p_s) const { return { x * p_s, y * p_s, z * p_s }; }
	_FORCE_INLINE_ WideVector3 operator/(const WideFloat &p_s) const { return { x / p_s, y / p_s, z / p_s }; }
	_FORCE_INLINE_ WideFloat dot(const WideVector3 &p_o) const { return x * p_o.x + y * p_o.y + z * p_o.z; }
	_FORCE_INLINE_ WideVector3 cross(const WideVector3 &p_o) const { return { y * p_o.z - z * p_o.y, z * p_o.x - x * p_o.z, x * p_o.y - y * p_o.x }; }
	_FORCE_INLINE_ WideFloat length() const { return dot(*this).sqrt(); }
	_FORCE_INLINE_ WideMask is_finite() const { return x.is_finite() & y.is_finite() & z.is_finite(); }
	static _FORCE_INLINE_ WideVector3 select(const WideMask &p_mask, const WideVector3 &p_a, const WideVector3 &p_b) {
		return { WideFloat::select(p_mask, p_a.x, p_b.x), WideFloat::select(p_mask, p_a.y, p_b.y), WideFloat::select(p_mask, p_a.z, p_b.z) };
	}
	static _FORCE_INLINE_ WideVector3 where(const WideMask &p_mask, const WideVector3 &p_a) {
		return { WideFloat::where(p_mask, p_a.x), WideFloat::where(p_mask, p_a.y), WideFloat::where(p_mask, p_a.z) };
	}
	// A zero vector stays zero, as Vector3's.
	_FORCE_INLINE_ WideVector3 normalized() const {
		const WideFloat l = length();
		return where(l > 0.0f, *this / l);
	}
};
