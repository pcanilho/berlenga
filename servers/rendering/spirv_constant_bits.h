/**************************************************************************/
/*  spirv_constant_bits.h                                                 */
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

#pragma once

#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"

// Which bits of its specialization constants a SPIR-V module reads. A renderer packs many switches into one constant; a
// module that ANDs it with only some of them compiles to the same code whatever the others are. With the unread bits
// cleared, the driver isn't asked to compile that code again when one of them flips (docs/ideas/pipeline-precompilation.md).
struct SPIRVConstantBits {
	struct Constant {
		uint32_t constant_id = 0;
		uint32_t bits = 0; // Read bits. All of them when the use isn't an AND or a right shift with a constant.
	};
	LocalVector<Constant> constants; // The ones the module declares.

	uint32_t get_bits(uint32_t p_constant_id) const {
		for (const Constant &c : constants) {
			if (c.constant_id == p_constant_id) {
				return c.bits;
			}
		}
		return 0; // Not declared: its value changes nothing.
	}

	// False when the module can't be read: every bit counts then.
	bool parse(const uint32_t *p_words, uint32_t p_word_count) {
		constants.clear();
		if (p_word_count < 5 || p_words[0] != 0x07230203) {
			return false;
		}
		enum {
			OP_CONSTANT = 43,
			OP_SPEC_CONSTANT_TRUE = 48,
			OP_SPEC_CONSTANT_FALSE = 49,
			OP_SPEC_CONSTANT = 50,
			OP_SPEC_CONSTANT_OP = 52,
			OP_DECORATE = 71,
			OP_MEMBER_DECORATE = 72,
			OP_VECTOR_SHUFFLE = 79,
			OP_COMPOSITE_EXTRACT = 81,
			OP_COMPOSITE_INSERT = 82,
			OP_SHIFT_RIGHT_LOGICAL = 194,
			OP_BITWISE_AND = 199,
			DECORATION_SPEC_ID = 1,
		};
		HashMap<uint32_t, uint32_t> spec_ids; // SPIR-V id to index in constants. A module declares them before any use.
		HashMap<uint32_t, uint32_t> values; // 32-bit constants.
		for (uint32_t i = 5; i < p_word_count;) {
			const uint32_t op = p_words[i] & 0xffff;
			const uint32_t length = p_words[i] >> 16;
			if (length == 0 || length > p_word_count - i) {
				constants.clear();
				return false;
			}
			const uint32_t *w = p_words + i;
			i += length;

			if (op == OP_DECORATE) {
				if (length == 4 && w[2] == DECORATION_SPEC_ID) {
					spec_ids.insert(w[1], constants.size());
					constants.push_back({ w[3], 0 });
				}
				continue;
			}
			if (op == OP_CONSTANT) {
				if (length == 4) {
					values.insert(w[2], w[3]);
				}
				continue;
			}
			// Names, sources, entry points, modes and extensions hold no ids of constants, and neither do types but arrays
			// (28, whose length may be one). The specialization constants themselves are declarations.
			if (op <= 18 && op != 12) {
				continue;
			}
			if ((op >= 19 && op <= 39 && op != 28) || op == OP_MEMBER_DECORATE || op == OP_SPEC_CONSTANT_TRUE || op == OP_SPEC_CONSTANT_FALSE || op == OP_SPEC_CONSTANT) {
				continue;
			}

			// The other operands may be literals that happen to equal an id: such a use only counts too many bits.
			uint32_t first = 1;
			uint32_t last = length;
			uint32_t operation = op;
			if (op == OP_SPEC_CONSTANT_OP) {
				operation = length > 3 ? w[3] : 0;
				first = 4;
			} else if (op == OP_VECTOR_SHUFFLE || op == OP_COMPOSITE_INSERT) {
				first = 3;
				last = MIN(length, 5u);
			} else if (op == OP_COMPOSITE_EXTRACT) {
				first = 3;
				last = MIN(length, 4u);
			}
			for (uint32_t k = first; k < last; k++) {
				const uint32_t *index = spec_ids.getptr(w[k]);
				if (!index) {
					continue;
				}
				uint32_t bits = UINT32_MAX;
				// Operands of a binary operation: the last two words.
				if (operation == OP_BITWISE_AND && length >= 5 && k >= length - 2) {
					const uint32_t *mask = values.getptr(w[k == length - 1 ? length - 2 : length - 1]);
					bits = mask ? *mask : UINT32_MAX;
				} else if (operation == OP_SHIFT_RIGHT_LOGICAL && length >= 5 && k == length - 2) {
					const uint32_t *shift = values.getptr(w[length - 1]);
					bits = shift && *shift < 32 ? UINT32_MAX << *shift : UINT32_MAX;
				}
				constants[*index].bits |= bits;
			}
		}
		return true;
	}
};
