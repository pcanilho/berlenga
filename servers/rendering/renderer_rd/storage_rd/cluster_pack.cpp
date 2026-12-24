/**************************************************************************/
/*  cluster_pack.cpp                                                      */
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

#include "cluster_pack.h"

#include "core/math/math_funcs.h"
#include "core/templates/hash_map.h"
#include "core/templates/hashfuncs.h"
#include "core/templates/local_vector.h"

#include "modules/modules_enabled.gen.h" // For meshoptimizer.

#ifdef MODULE_MESHOPTIMIZER_ENABLED
#include "thirdparty/meshoptimizer/meshoptimizer.h"
#endif

namespace {

constexpr uint32_t TABLE_ROW_WORDS = 28; // MeshStorage::CLUSTER_ROW_SIZE

struct Group {
	uint32_t words[ClusterPack::GROUP_WORDS]; // sphere, error

	bool operator==(const Group &p_other) const { return memcmp(words, p_other.words, sizeof(words)) == 0; }
	uint32_t hash() const { return hash_murmur3_buffer(words, sizeof(words)); }
};

uint32_t bits_for(uint32_t p_max) {
	uint32_t bits = 0;
	while (p_max) {
		bits++;
		p_max >>= 1;
	}
	return bits;
}

void put_bits(LocalVector<uint32_t> &r_words, uint32_t p_first_word, uint32_t p_index, uint32_t p_bits, uint32_t p_value) {
	if (p_bits == 0) {
		return;
	}
	const uint32_t bit = p_index * p_bits;
	const uint32_t word = p_first_word + (bit >> 5);
	const uint64_t shifted = uint64_t(p_value) << (bit & 31);
	r_words[word] |= uint32_t(shifted);
	if ((bit & 31) + p_bits > 32) {
		r_words[word + 1] |= uint32_t(shifted >> 32);
	}
}

uint32_t get_bits(const uint32_t *p_words, uint32_t p_index, uint32_t p_bits) {
	if (p_bits == 0) {
		return 0;
	}
	const uint32_t bit = p_index * p_bits;
	uint64_t value = p_words[bit >> 5];
	if ((bit & 31) + p_bits > 32) {
		value |= uint64_t(p_words[(bit >> 5) + 1]) << 32;
	}
	return uint32_t((value >> (bit & 31)) & ((uint64_t(1) << p_bits) - 1));
}

uint32_t words_for(uint32_t p_count, uint32_t p_bits) {
	return (p_count * p_bits + 31) / 32;
}

// The vertices in runs, each within 2^p_bits of its lowest: how many, and the lowest of each if asked for (by vertex:
// where a run starts, else 0xFFFFFFFF).
uint32_t split_runs(const uint32_t *p_vertices, uint32_t p_count, uint32_t p_bits, uint32_t *r_lowest) {
	const uint64_t span = uint64_t(1) << p_bits;
	uint32_t runs = 0;
	uint32_t start = 0;
	uint32_t low = 0;
	uint32_t high = 0;
	for (uint32_t i = 0; i < p_count; i++) {
		const uint32_t v = p_vertices[i];
		if (i == 0 || uint64_t(MAX(high, v)) - MIN(low, v) >= span) {
			runs++;
			start = i;
			low = high = v;
		} else {
			low = MIN(low, v);
			high = MAX(high, v);
			if (r_lowest) {
				r_lowest[i] = 0xFFFFFFFFu;
			}
		}
		if (r_lowest) {
			r_lowest[start] = low;
		}
	}
	return runs;
}

// The cone in 8 bits a value, the cutoff raised by what the axis loses, as meshoptimizer's own (cone_cutoff_s8).
uint32_t pack_cone(const float *p_cone) {
	uint32_t packed = 0;
	float loss = 0.0f;
	for (uint32_t i = 0; i < 3; i++) {
		const int axis = CLAMP(int(Math::round(p_cone[i] * 127.0f)), -127, 127);
		loss += Math::abs(axis / 127.0f - p_cone[i]);
		packed |= (uint32_t(axis) & 0xFF) << (i * 8);
	}
	const int cutoff = CLAMP(int(127.0f * (p_cone[3] + loss) + 1.0f), -127, 127);
	return packed | ((uint32_t(cutoff) & 0xFF) << 24);
}

// The header, the rows but for their triangles (words 5 and 6), and the groups.
void put_rows(LocalVector<uint32_t> &r_words, const uint32_t *p_table, uint32_t p_count) {
	r_words.resize_initialized(ClusterPack::HEADER_WORDS + p_count * ClusterPack::ROW_WORDS);
	LocalVector<Group> groups;
	HashMap<Group, uint32_t> group_of;
	const auto add_group = [&](const uint32_t *p_sphere, uint32_t p_error) {
		Group group;
		memcpy(group.words, p_sphere, 4 * sizeof(uint32_t));
		group.words[4] = p_error;
		const uint32_t *known = group_of.getptr(group);
		if (known) {
			return *known;
		}
		group_of.insert(group, groups.size());
		groups.push_back(group);
		return groups.size() - 1;
	};
	for (uint32_t c = 0; c < p_count; c++) {
		const uint32_t *from = p_table + c * TABLE_ROW_WORDS;
		uint32_t *row = r_words.ptr() + ClusterPack::HEADER_WORDS + c * ClusterPack::ROW_WORDS;
		memcpy(row, from, 4 * sizeof(uint32_t));
		row[4] = pack_cone(reinterpret_cast<const float *>(from + 4));
		row[7] = add_group(from + 16, from[24]);
		row[8] = reinterpret_cast<const float *>(from)[25] < 0.0f ? ClusterPack::NO_GROUP : add_group(from + 20, from[25]);
	}
	const uint32_t first_group = r_words.size();
	r_words.resize(first_group + groups.size() * ClusterPack::GROUP_WORDS);
	if (groups.size()) {
		memcpy(r_words.ptr() + first_group, groups.ptr(), groups.size() * sizeof(Group));
	}
	r_words[0] = p_count;
	r_words[1] = first_group;
	r_words[2] = groups.size();
	r_words[3] = r_words.size();
}

// A half float no smaller than p_value.
uint32_t half_up(float p_value) {
	uint32_t half = Math::make_half_float(p_value);
	while (Math::half_to_float(half) < p_value && half < 0x7C00) {
		half++;
	}
	return half;
}

Vector<uint8_t> to_bytes(const LocalVector<uint32_t> &p_words) {
	Vector<uint8_t> bytes;
	bytes.resize(uint64_t(p_words.size()) * sizeof(uint32_t));
	memcpy(bytes.ptrw(), p_words.ptr(), bytes.size());
	return bytes;
}

} // namespace

Vector<uint8_t> ClusterPack::encode_rows(const Vector<uint8_t> &p_table, uint32_t p_count) {
	ERR_FAIL_COND_V(uint64_t(p_table.size()) < uint64_t(p_count) * TABLE_ROW_WORDS * sizeof(uint32_t), Vector<uint8_t>());
	const uint32_t *table = reinterpret_cast<const uint32_t *>(p_table.ptr());
	LocalVector<uint32_t> words;
	put_rows(words, table, p_count);
	for (uint32_t c = 0; c < p_count; c++) {
		const uint32_t *from = table + c * TABLE_ROW_WORDS;
		uint32_t *row = words.ptr() + HEADER_WORDS + c * ROW_WORDS;
		row[5] = from[12];
		row[6] = (from[13] / 3 - 1) | (half_up(reinterpret_cast<const float *>(from)[14]) << 16);
	}
	return to_bytes(words);
}

Vector<uint8_t> ClusterPack::encode(const Vector<uint8_t> &p_table, uint32_t p_count, const Vector<uint8_t> &p_indices, bool p_index_16) {
	ERR_FAIL_COND_V(uint64_t(p_table.size()) < uint64_t(p_count) * TABLE_ROW_WORDS * sizeof(uint32_t), Vector<uint8_t>());
	const uint32_t *table = reinterpret_cast<const uint32_t *>(p_table.ptr());
	const uint32_t index_count = p_indices.size() / (p_index_16 ? 2 : 4);

	LocalVector<uint32_t> words;
	put_rows(words, table, p_count);

	for (uint32_t c = 0; c < p_count; c++) {
		const uint32_t first = table[c * TABLE_ROW_WORDS + 12];
		const uint32_t corners = table[c * TABLE_ROW_WORDS + 13];
		ERR_FAIL_COND_V(corners == 0 || corners % 3 != 0 || corners > MAX_TRIANGLES * 3 || uint64_t(first) + corners > index_count, Vector<uint8_t>());
		uint32_t vertices[MAX_TRIANGLES * 3];
		uint8_t local[MAX_TRIANGLES * 3];
		uint32_t vertex_count = 0;
		uint32_t slots[1024]; // vertex to local vertex, open addressing
		memset(slots, 0xFF, sizeof(slots));
		for (uint32_t k = 0; k < corners; k++) {
			uint32_t v;
			if (p_index_16) {
				uint16_t x;
				memcpy(&x, p_indices.ptr() + (first + k) * 2, 2);
				v = x;
			} else {
				memcpy(&v, p_indices.ptr() + (first + k) * 4, 4);
			}
			uint32_t slot = hash_fmix32(v) & 1023;
			while (slots[slot] != 0xFFFFFFFFu && vertices[slots[slot]] != v) {
				slot = (slot + 1) & 1023;
			}
			if (slots[slot] == 0xFFFFFFFFu) {
				if (vertex_count == MAX_VERTICES) {
					return Vector<uint8_t>();
				}
				slots[slot] = vertex_count;
				vertices[vertex_count++] = v;
			}
			local[k] = uint8_t(slots[slot]);
		}
#ifdef MODULE_MESHOPTIMIZER_ENABLED
		// Triangles that share vertices next to each other, so the references back are short.
		meshopt_optimizeMeshlet(vertices, local, corners / 3, vertex_count);
#endif
		uint32_t rank[MAX_VERTICES]; // per local vertex: 1 + its place among the vertices in the order they are first named
		memset(rank, 0, sizeof(rank));
		uint32_t named[MAX_VERTICES];
		uint8_t back[MAX_TRIANGLES * 3];
		uint32_t flags[MAX_TRIANGLES * 3 / 32] = {};
		uint32_t before[3] = {};
		uint32_t named_count = 0;
		uint32_t back_count = 0;
		uint32_t back_max = 0;
		uint32_t lowest = 0xFFFFFFFFu;
		uint32_t highest = 0;
		for (uint32_t k = 0; k < corners; k++) {
			if (k % 32 == 0) {
				before[k / 128] |= named_count << (k / 32 % 4 * 8);
			}
			uint32_t &r = rank[local[k]];
			if (r == 0) {
				const uint32_t v = vertices[local[k]];
				named[named_count] = v;
				r = ++named_count;
				lowest = MIN(lowest, v);
				highest = MAX(highest, v);
				flags[k / 32] |= 1u << (k % 32);
			} else {
				back[back_count] = uint8_t(named_count - r);
				back_max = MAX(back_max, uint32_t(back[back_count]));
				back_count++;
			}
		}
		const uint32_t vertex_bits = bits_for(highest - lowest);
		const uint32_t back_bits = bits_for(back_max);
		const uint32_t flag_words = (corners + 31) / 32;
		const uint32_t at = words.size();
		// A leaf's or a strip's vertices follow one another in the mesh, while a cluster takes leaves from all over it: runs
		// of vertices near each other, where they and their lowests take less than one run for all.
		const uint32_t run_words = (named_count + 31) / 32;
		uint32_t base_bits = 0; // 0: one run, from the cluster's lowest
		uint32_t offset_bits = vertex_bits;
		uint32_t vertices_at = at + DATA_HEADER_WORDS + flag_words;
		uint32_t run_count = 0;
		uint32_t smallest = words_for(named_count, vertex_bits);
		for (uint32_t bits = 0; bits < vertex_bits; bits++) {
			const uint32_t runs = split_runs(named, named_count, bits, nullptr);
			const uint32_t size = run_words + (run_words + 3) / 4 + words_for(named_count, bits) + words_for(runs, vertex_bits);
			if (size < smallest) {
				smallest = size;
				base_bits = vertex_bits;
				offset_bits = bits;
				run_count = runs;
			}
		}
		if (base_bits) {
			vertices_at += run_words + (run_words + 3) / 4;
		}
		const uint32_t back_at = vertices_at + words_for(named_count, offset_bits);
		const uint32_t bases_at = back_at + words_for(back_count, back_bits);
		words.resize_initialized(bases_at + words_for(run_count, base_bits));
		words[at] = lowest;
		memcpy(words.ptr() + at + 1, before, sizeof(before));
		memcpy(words.ptr() + at + DATA_HEADER_WORDS, flags, flag_words * sizeof(uint32_t));
		uint32_t runs[MAX_VERTICES];
		if (base_bits) {
			split_runs(named, named_count, offset_bits, runs);
		} else {
			runs[0] = lowest;
		}
		uint32_t run = 0; // 1 + the run in hand
		uint32_t base = lowest;
		for (uint32_t i = 0; i < named_count; i++) {
			if (base_bits) {
				uint32_t *run_flags = words.ptr() + at + DATA_HEADER_WORDS + flag_words;
				if (i % 32 == 0) {
					run_flags[run_words + i / 128] |= run << (i / 32 % 4 * 8);
				}
				if (runs[i] != 0xFFFFFFFFu) {
					run_flags[i / 32] |= 1u << (i % 32);
					base = runs[i];
					put_bits(words, bases_at, run++, base_bits, base - lowest);
				}
			}
			put_bits(words, vertices_at, i, offset_bits, named[i] - base);
		}
		for (uint32_t i = 0; i < back_count; i++) {
			put_bits(words, back_at, i, back_bits, back[i]);
		}
		uint32_t *row = words.ptr() + HEADER_WORDS + c * ROW_WORDS;
		row[5] = at;
		row[6] = (corners / 3 - 1) | ((named_count - 1) << 7) | (offset_bits << 15) | (base_bits << 21) | (back_bits << 27);
	}
	words[3] = words.size();
	return to_bytes(words);
}

Vector<uint32_t> ClusterPack::decode(const Vector<uint8_t> &p_pack, uint32_t p_cluster) {
	const uint32_t *words = reinterpret_cast<const uint32_t *>(p_pack.ptr());
	ERR_FAIL_COND_V(p_pack.size() < int64_t(HEADER_WORDS * sizeof(uint32_t)) || p_cluster >= words[0], Vector<uint32_t>());
	const uint32_t *row = words + HEADER_WORDS + p_cluster * ROW_WORDS;
	const uint32_t corners = ((row[6] & 0x7F) + 1) * 3;
	const uint32_t vertex_count = ((row[6] >> 7) & 0xFF) + 1;
	const uint32_t offset_bits = (row[6] >> 15) & 0x3F;
	const uint32_t base_bits = (row[6] >> 21) & 0x3F;
	const uint32_t back_bits = row[6] >> 27;
	const uint32_t *data = words + row[5];
	const uint32_t *flags = data + DATA_HEADER_WORDS;
	const uint32_t *run_flags = flags + (corners + 31) / 32;
	const uint32_t run_words = (vertex_count + 31) / 32;
	const uint32_t *offsets = base_bits ? run_flags + run_words + (run_words + 3) / 4 : run_flags;
	const uint32_t *back = offsets + words_for(vertex_count, offset_bits);
	const uint32_t *bases = back + words_for(corners - vertex_count, back_bits);
	// How many bits are set before the p_index-th, with the count before each word at p_before.
	const auto rank = [](const uint32_t *p_flags, const uint32_t *p_before, uint32_t p_index) {
		const uint32_t w = p_index / 32;
		uint32_t count = (p_before[w / 4] >> (w % 4 * 8)) & 0xFF;
		for (uint32_t b = 0; b < p_index % 32; b++) {
			count += (p_flags[w] >> b) & 1;
		}
		return count;
	};
	Vector<uint32_t> out;
	for (uint32_t k = 0; k < corners; k++) {
		const uint32_t named = rank(flags, data + 1, k);
		const uint32_t i = ((flags[k / 32] >> (k % 32)) & 1) ? named : named - 1 - get_bits(back, k - named, back_bits);
		uint32_t base = data[0];
		if (base_bits) {
			const uint32_t run = rank(run_flags, run_flags + run_words, i) + ((run_flags[i / 32] >> (i % 32)) & 1) - 1;
			base += get_bits(bases, run, base_bits);
		}
		out.push_back(base + get_bits(offsets, i, offset_bits));
	}
	return out;
}
