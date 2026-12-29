/**************************************************************************/
/*  test_spirv_relaxed_to_half.cpp                                        */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_spirv_relaxed_to_half)

#include "drivers/metal/spirv_relaxed_to_half.h"

namespace TestSPIRVRelaxedToHalf {

struct Module {
	LocalVector<uint32_t> words;

	Module() {
		for (uint32_t word : { 0x07230203u, 0x00010300u, 0u, 32u, 0u }) {
			words.push_back(word);
		}
	}

	void op(uint32_t p_code, std::initializer_list<uint32_t> p_words) {
		words.push_back(uint32_t(p_words.size() + 1) << 16 | p_code);
		for (uint32_t word : p_words) {
			words.push_back(word);
		}
	}
};

enum {
	EXT_INST_IMPORT = 11,
	EXT_INST = 12,
	CAPABILITY = 17,
	TYPE_FLOAT = 22,
	TYPE_VECTOR = 23,
	CONSTANT = 43,
	FUNCTION = 54,
	DECORATE = 71,
	COMPOSITE_CONSTRUCT = 80,
	F_CONVERT = 115,
	F_ADD = 129,
	F_MUL = 133,
	F_FLOAT = 1,
	F_VEC2 = 2,
	F_GLSL = 3,
	F_HALF_CONSTANT = 4,
	F_HUGE_CONSTANT = 5,
	F_TINY_CONSTANT = 6,
	F_A = 10, // The operations' results: from here.
};

// Types and constants, the marks, then the start of a function.
static Module begin(std::initializer_list<uint32_t> p_relaxed, uint32_t p_exact = 0) {
	Module m;
	m.op(CAPABILITY, { 1 });
	m.op(EXT_INST_IMPORT, { F_GLSL, 0x4c534c47, 0x6474732e, 0x3035342e, 0 });
	for (uint32_t id : p_relaxed) {
		m.op(DECORATE, { id, 0 });
	}
	if (p_exact) {
		m.op(DECORATE, { p_exact, 42 });
	}
	m.op(TYPE_FLOAT, { F_FLOAT, 32 });
	m.op(TYPE_VECTOR, { F_VEC2, F_FLOAT, 2 });
	m.op(CONSTANT, { F_FLOAT, F_HALF_CONSTANT, 0x3f000000 }); // 0.5
	m.op(CONSTANT, { F_FLOAT, F_HUGE_CONSTANT, 0x49742400 }); // 1000000.0
	m.op(CONSTANT, { F_FLOAT, F_TINY_CONSTANT, 0x358637bd }); // 0.000001
	m.op(FUNCTION, { 7, 8, 0, 9 });
	return m;
}

// How many instructions have this code and, unless it is 0, this type.
static int count(const LocalVector<uint32_t> &p_words, uint32_t p_code, uint32_t p_type = 0) {
	int found = 0;
	for (uint32_t i = 5; i < p_words.size(); i += p_words[i] >> 16) {
		found += (p_words[i] & 0xffff) == p_code && (p_type == 0 || p_words[i + 1] == p_type);
	}
	return found;
}

static uint32_t half_type(const LocalVector<uint32_t> &p_words) {
	for (uint32_t i = 5; i < p_words.size(); i += p_words[i] >> 16) {
		if ((p_words[i] & 0xffff) == TYPE_FLOAT && p_words[i + 2] == 16) {
			return p_words[i + 1];
		}
	}
	return 0;
}

TEST_CASE("[SPIRVRelaxedToHalf] Marked operations run in 16 bits, the others stay") {
	Module m = begin({ F_A, F_A + 1 });
	m.op(F_MUL, { F_FLOAT, F_A, F_HALF_CONSTANT, F_HALF_CONSTANT });
	m.op(F_ADD, { F_FLOAT, F_A + 1, F_A, F_HALF_CONSTANT });
	m.op(F_ADD, { F_FLOAT, F_A + 2, F_A + 1, F_HALF_CONSTANT });
	LocalVector<uint32_t> out;
	REQUIRE(SPIRVRelaxedToHalf::convert(m.words.ptr(), m.words.size(), out));
	const uint32_t half = half_type(out);
	REQUIRE(half != 0);
	CHECK(count(out, CAPABILITY, 9) == 1);
	CHECK(count(out, F_MUL, half) == 1);
	CHECK(count(out, F_ADD, half) == 1);
	CHECK(count(out, F_ADD, F_FLOAT) == 1);
	// To 16 bits: the constant once for each operation, and not the first one's result. Back: each result.
	CHECK(count(out, F_CONVERT, half) == 2);
	CHECK(count(out, F_CONVERT, F_FLOAT) == 2);
	CHECK(out[3] > m.words[3]);
}

TEST_CASE("[SPIRVRelaxedToHalf] Vectors and built-in functions") {
	Module m = begin({ F_A, F_A + 1 });
	m.op(COMPOSITE_CONSTRUCT, { F_VEC2, F_A, F_HALF_CONSTANT, F_HALF_CONSTANT });
	m.op(EXT_INST, { F_FLOAT, F_A + 1, F_GLSL, 66, F_A }); // length()
	LocalVector<uint32_t> out;
	REQUIRE(SPIRVRelaxedToHalf::convert(m.words.ptr(), m.words.size(), out));
	CHECK(count(out, EXT_INST, half_type(out)) == 1);
	CHECK(count(out, TYPE_VECTOR) == 2);
	CHECK(count(out, COMPOSITE_CONSTRUCT, F_VEC2) == 0);
}

TEST_CASE("[SPIRVRelaxedToHalf] A constant that 16 bits can't hold keeps its operation as it is") {
	for (uint32_t constant : { uint32_t(F_HUGE_CONSTANT), uint32_t(F_TINY_CONSTANT) }) {
		Module m = begin({ F_A });
		m.op(F_MUL, { F_FLOAT, F_A, F_HALF_CONSTANT, constant });
		LocalVector<uint32_t> out;
		CHECK_FALSE(SPIRVRelaxedToHalf::convert(m.words.ptr(), m.words.size(), out));
	}
}

TEST_CASE("[SPIRVRelaxedToHalf] Nothing marked, or marked as exact too") {
	LocalVector<uint32_t> out;
	Module unmarked = begin({});
	unmarked.op(F_MUL, { F_FLOAT, F_A, F_HALF_CONSTANT, F_HALF_CONSTANT });
	CHECK_FALSE(SPIRVRelaxedToHalf::convert(unmarked.words.ptr(), unmarked.words.size(), out));
	Module exact = begin({ F_A }, F_A);
	exact.op(F_MUL, { F_FLOAT, F_A, F_HALF_CONSTANT, F_HALF_CONSTANT });
	CHECK_FALSE(SPIRVRelaxedToHalf::convert(exact.words.ptr(), exact.words.size(), out));
	CHECK(out.is_empty());
}

} // namespace TestSPIRVRelaxedToHalf
