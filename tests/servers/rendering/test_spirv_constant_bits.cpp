/**************************************************************************/
/*  test_spirv_constant_bits.cpp                                          */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_spirv_constant_bits)

#include "servers/rendering/spirv_constant_bits.h"

namespace TestSPIRVConstantBits {

static void _op(LocalVector<uint32_t> &r_words, uint32_t p_op, std::initializer_list<uint32_t> p_operands) {
	r_words.push_back(uint32_t(p_operands.size() + 1) << 16 | p_op);
	for (uint32_t operand : p_operands) {
		r_words.push_back(operand);
	}
}

// uint flags (constant_id 0) as id 10, bool (constant_id 3) as id 11; 20 = 0x8000, 21 = 28, 22 = 0x3.
static LocalVector<uint32_t> _module() {
	LocalVector<uint32_t> words;
	for (uint32_t word : { 0x07230203u, 0x00010600u, 0u, 100u, 0u }) {
		words.push_back(word);
	}
	_op(words, 72, { 1, 10, 35, 10 }); // OpMemberDecorate: member 10 at offset 10, no use of id 10.
	_op(words, 71, { 10, 1, 0 });
	_op(words, 71, { 11, 1, 3 });
	_op(words, 21, { 2, 32, 0 });
	_op(words, 50, { 2, 10, 0 });
	_op(words, 48, { 3, 11 });
	_op(words, 43, { 2, 20, 0x8000 });
	_op(words, 43, { 2, 21, 28 });
	_op(words, 43, { 2, 22, 0x3 });
	return words;
}

TEST_CASE("[SPIRVConstantBits] The bits a module reads of its specialization constants") {
	SPIRVConstantBits bits;

	SUBCASE("Declared and never read") {
		const LocalVector<uint32_t> words = _module();
		REQUIRE(bits.parse(words.ptr(), words.size()));
		CHECK(bits.constants.size() == 2);
		CHECK(bits.get_bits(0) == 0);
		CHECK(bits.get_bits(3) == 0);
		CHECK_MESSAGE(bits.get_bits(7) == 0, "A constant the module doesn't declare changes nothing.");
	}

	SUBCASE("ANDs with constants, either way round, folded or in the code") {
		LocalVector<uint32_t> words = _module();
		_op(words, 52, { 2, 30, 199, 10, 20 });
		_op(words, 199, { 2, 31, 22, 10 });
		REQUIRE(bits.parse(words.ptr(), words.size()));
		CHECK(bits.get_bits(0) == 0x8003);
	}

	SUBCASE("A field in the top bits") {
		LocalVector<uint32_t> words = _module();
		_op(words, 52, { 2, 30, 194, 10, 21 });
		REQUIRE(bits.parse(words.ptr(), words.size()));
		CHECK(bits.get_bits(0) == 0xf0000000);
	}

	SUBCASE("Any other use reads all of it") {
		LocalVector<uint32_t> words = _module();
		_op(words, 128, { 2, 30, 10, 20 }); // OpIAdd
		_op(words, 169, { 2, 31, 11, 20, 22 }); // OpSelect on the bool
		REQUIRE(bits.parse(words.ptr(), words.size()));
		CHECK(bits.get_bits(0) == UINT32_MAX);
		CHECK(bits.get_bits(3) == UINT32_MAX);
	}

	SUBCASE("The amount of a shift, and an AND with a value of the shader") {
		LocalVector<uint32_t> words = _module();
		_op(words, 194, { 2, 30, 20, 10 });
		REQUIRE(bits.parse(words.ptr(), words.size()));
		CHECK(bits.get_bits(0) == UINT32_MAX);

		words = _module();
		_op(words, 199, { 2, 30, 10, 77 });
		REQUIRE(bits.parse(words.ptr(), words.size()));
		CHECK(bits.get_bits(0) == UINT32_MAX);
	}

	SUBCASE("Not SPIR-V, or cut off") {
		LocalVector<uint32_t> words = _module();
		words.push_back(6 << 16 | 52);
		CHECK_FALSE(bits.parse(words.ptr(), words.size()));
		words[0] = 1;
		CHECK_FALSE(bits.parse(words.ptr(), words.size()));
	}
}

} // namespace TestSPIRVConstantBits
