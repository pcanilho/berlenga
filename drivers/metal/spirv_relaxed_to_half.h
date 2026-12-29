/**************************************************************************/
/*  spirv_relaxed_to_half.h                                               */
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

#include "core/templates/local_vector.h"

#include <cstring>

// Turns the operations a shader marks `mediump` (SPIR-V: RelaxedPrecision) into explicit 16-bit ones. Vulkan drivers of phones do
// it themselves; SPIRV-Cross ignores the mark when it writes Metal's language, so those operations would run in 32 bits there.
// Same idea as SPIRV-Tools' --convert-relaxed-to-half ("Automatic RelaxedPrecision Decoration and Conversion in Spirv-Opt",
// LunarG, written for iOS through MoltenVK), without that library: it only converts the operations. Variables, parameters and
// interfaces keep their types, and Metal's compiler removes the conversions there and back.
class SPIRVRelaxedToHalf {
	enum Op {
		OP_EXT_INST_IMPORT = 11,
		OP_EXT_INST = 12,
		OP_CAPABILITY = 17,
		OP_TYPE_FLOAT = 22,
		OP_TYPE_VECTOR = 23,
		OP_CONSTANT = 43,
		OP_CONSTANT_COMPOSITE = 44,
		OP_FUNCTION = 54,
		OP_DECORATE = 71,
		OP_VECTOR_EXTRACT_DYNAMIC = 77,
		OP_VECTOR_SHUFFLE = 79,
		OP_COMPOSITE_CONSTRUCT = 80,
		OP_COMPOSITE_EXTRACT = 81,
		OP_F_CONVERT = 115,
		OP_F_NEGATE = 127,
		OP_F_ADD = 129,
		OP_F_SUB = 131,
		OP_F_MUL = 133,
		OP_F_DIV = 136,
		OP_F_REM = 140,
		OP_F_MOD = 141,
		OP_VECTOR_TIMES_SCALAR = 142,
		OP_DOT = 148,
		OP_SELECT = 169,
	};
	static constexpr uint32_t CAPABILITY_FLOAT16 = 9;
	static constexpr uint32_t DECORATION_RELAXED_PRECISION = 0;
	static constexpr uint32_t DECORATION_NO_CONTRACTION = 42;
	static constexpr uint32_t HEADER = 5;
	static constexpr uint32_t MAX_OPERANDS = 4;

	// The operands of an operation that are values: from the first word, up to the end.
	static bool _get_operands(const uint32_t *p_op, uint32_t p_length, uint32_t p_glsl, uint32_t &r_first, uint32_t &r_end) {
		r_first = 3;
		r_end = p_length;
		switch (p_op[0] & 0xffff) {
			case OP_F_NEGATE:
			case OP_F_ADD:
			case OP_F_SUB:
			case OP_F_MUL:
			case OP_F_DIV:
			case OP_F_REM:
			case OP_F_MOD:
			case OP_VECTOR_TIMES_SCALAR:
			case OP_DOT:
			case OP_COMPOSITE_CONSTRUCT:
				return true;
			case OP_VECTOR_EXTRACT_DYNAMIC:
			case OP_COMPOSITE_EXTRACT:
				r_end = 4;
				return true;
			case OP_VECTOR_SHUFFLE:
				r_end = 5;
				return true;
			case OP_SELECT:
				r_first = 4;
				return true;
			case OP_EXT_INST: {
				// GLSL.std.450, only those with nothing but floats: no pointers, integers, matrices or packed values.
				r_first = 5;
				const uint32_t f = p_op[4];
				return p_op[3] == p_glsl && ((f >= 1 && f <= 4) || f == 6 || (f >= 8 && f <= 32) || f == 37 || f == 40 || f == 43 || f == 46 || (f >= 48 && f <= 50) || (f >= 66 && f <= 72) || (f >= 79 && f <= 81));
			}
		}
		return false;
	}

public:
	// False: nothing to convert, r_spirv is untouched.
	static bool convert(const uint32_t *p_spirv, uint32_t p_size, LocalVector<uint32_t> &r_spirv) {
		if (p_size <= HEADER) {
			return false;
		}
		const uint32_t id_count = p_spirv[3];
		enum : uint8_t {
			RELAXED = 1,
			EXACT = 2,
			OUT_OF_RANGE = 4, // A constant that 16 bits can't hold.
		};
		LocalVector<uint8_t> flags;
		LocalVector<uint32_t> type_of; // Value to type.
		LocalVector<uint8_t> width; // 32-bit float type to its number of components.
		flags.resize_initialized(id_count);
		type_of.resize_initialized(id_count);
		width.resize_initialized(id_count);
		uint32_t full[5] = {};
		uint32_t half[5] = {};
		uint32_t glsl = 0;
		uint32_t functions = 0;
		bool has_capability = false;
		bool any_relaxed = false;

		for (uint32_t i = HEADER; i < p_size;) {
			const uint32_t *op = p_spirv + i;
			const uint32_t length = op[0] >> 16;
			if (length == 0 || i + length > p_size) {
				return false;
			}
			const uint32_t code = op[0] & 0xffff;
			if (code == OP_FUNCTION) {
				functions = i;
				break;
			}
			switch (code) {
				case OP_CAPABILITY: {
					has_capability = has_capability || op[1] == CAPABILITY_FLOAT16;
				} break;
				case OP_EXT_INST_IMPORT: {
					if (length == 6 && strncmp((const char *)(op + 2), "GLSL.std.450", 16) == 0) {
						glsl = op[1];
					}
				} break;
				case OP_DECORATE: {
					if (op[2] == DECORATION_RELAXED_PRECISION) {
						flags[op[1]] |= RELAXED;
						any_relaxed = true;
					} else if (op[2] == DECORATION_NO_CONTRACTION) {
						flags[op[1]] |= EXACT;
					}
				} break;
				case OP_TYPE_FLOAT: {
					if (op[2] == 32) {
						full[1] = op[1];
						width[op[1]] = 1;
					} else if (op[2] == 16 && length == 3) {
						half[1] = op[1];
					}
				} break;
				case OP_TYPE_VECTOR: {
					if (op[2] == full[1] && full[1] != 0) {
						full[op[3]] = op[1];
						width[op[1]] = op[3];
					} else if (op[2] == half[1] && half[1] != 0) {
						half[op[3]] = op[1];
					}
				} break;
				case OP_CONSTANT: {
					type_of[op[2]] = op[1];
					if (width[op[1]] == 1) {
						float value;
						memcpy(&value, op + 3, sizeof(value));
						value = value < 0.0f ? -value : value;
						if (!(value <= 65504.0f) || (value > 0.0f && value < 6.103515625e-5f)) {
							flags[op[2]] |= OUT_OF_RANGE;
						}
					}
				} break;
				case OP_CONSTANT_COMPOSITE: {
					type_of[op[2]] = op[1];
					for (uint32_t j = 3; j < length; j++) {
						flags[op[2]] |= flags[op[j]] & OUT_OF_RANGE;
					}
				} break;
			}
			i += length;
		}
		if (functions == 0 || !any_relaxed || full[1] == 0) {
			return false;
		}

		uint32_t next_id = id_count;
		LocalVector<uint32_t> types;
		for (uint32_t i = 1; i <= 4; i++) {
			if (full[i] != 0 && half[i] == 0) {
				half[i] = next_id++;
				if (i == 1) {
					types.push_back((3 << 16) | OP_TYPE_FLOAT);
					types.push_back(half[1]);
					types.push_back(16);
				} else {
					types.push_back((4 << 16) | OP_TYPE_VECTOR);
					types.push_back(half[i]);
					types.push_back(half[1]);
					types.push_back(i);
				}
			}
		}

		LocalVector<uint32_t> body;
		body.reserve((p_size - functions) * 3 / 2);
		LocalVector<uint32_t> half_of; // A converted operation's result, to its 16-bit one.
		half_of.resize_initialized(id_count);
		bool converted = false;

		for (uint32_t i = functions; i < p_size;) {
			const uint32_t *op = p_spirv + i;
			const uint32_t length = op[0] >> 16;
			if (length == 0 || i + length > p_size) {
				return false;
			}
			i += length;
			// (An instruction without a result has no float type as its first operand.)
			const bool is_float = length >= 3 && op[1] < id_count && width[op[1]] != 0 && op[2] < id_count;
			uint32_t first = 0;
			uint32_t end = 0;
			bool convert_op = is_float && (flags[op[2]] & (RELAXED | EXACT)) == RELAXED && _get_operands(op, length, glsl, first, end) && end - first <= MAX_OPERANDS;
			for (uint32_t j = first; convert_op && j < end; j++) {
				convert_op = width[type_of[op[j]]] != 0 && !(flags[op[j]] & OUT_OF_RANGE);
			}
			if (is_float) {
				type_of[op[2]] = op[1];
			}
			if (!convert_op) {
				for (uint32_t j = 0; j < length; j++) {
					body.push_back(op[j]);
				}
				continue;
			}

			converted = true;
			uint32_t operands[MAX_OPERANDS];
			LocalVector<uint32_t> result;
			for (uint32_t j = 0; j < length; j++) {
				result.push_back(op[j]);
			}
			for (uint32_t j = first; j < end; j++) {
				uint32_t &id = operands[j - first];
				id = half_of[op[j]];
				for (uint32_t k = first; id == 0 && k < j; k++) {
					id = op[k] == op[j] ? operands[k - first] : 0;
				}
				if (id == 0) {
					id = next_id++;
					body.push_back((4 << 16) | OP_F_CONVERT);
					body.push_back(half[width[type_of[op[j]]]]);
					body.push_back(id);
					body.push_back(op[j]);
				}
				result[j] = id;
			}
			const uint32_t half_result = next_id++;
			result[1] = half[width[op[1]]];
			result[2] = half_result;
			half_of[op[2]] = half_result;
			for (uint32_t word : result) {
				body.push_back(word);
			}
			// For whoever still reads it in 32 bits.
			body.push_back((4 << 16) | OP_F_CONVERT);
			body.push_back(op[1]);
			body.push_back(op[2]);
			body.push_back(half_result);
		}
		if (!converted) {
			return false;
		}

		r_spirv.clear();
		r_spirv.reserve(functions + 2 + types.size() + body.size());
		for (uint32_t i = 0; i < HEADER; i++) {
			r_spirv.push_back(i == 3 ? next_id : p_spirv[i]);
		}
		if (!has_capability) {
			r_spirv.push_back((2 << 16) | OP_CAPABILITY);
			r_spirv.push_back(CAPABILITY_FLOAT16);
		}
		for (uint32_t i = HEADER; i < functions; i++) {
			r_spirv.push_back(p_spirv[i]);
		}
		for (uint32_t word : types) {
			r_spirv.push_back(word);
		}
		for (uint32_t word : body) {
			r_spirv.push_back(word);
		}
		return true;
	}
};
