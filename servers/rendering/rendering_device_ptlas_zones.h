/**************************************************************************/
/*  rendering_device_ptlas_zones.h                                        */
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

#include "core/math/vector3.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/templates/span.h"

// The zones that group a partitioned TLAS's instances into partitions (docs/ideas/partitioned-tlas.md): a sparse
// quadtree over the ground plane (x, z), leaves of leaf_size meters, LEVELS levels. As in NVIDIA's RTX Mega Geometry
// forest demo (vk_forest_ray_tracing, "zones": a zone gets a partition when its instances fit a target count and its
// parent's don't), partitions follow instance counts rather than fixed cells: dense ground gets small partitions, so a
// change rebuilds few instances; sparse ground gets large ones, so the top level stays small.
//
// The demo recomputes its zones every frame on the GPU. Here instances stay put between builds and every partition
// change rewrites its instances, so the zones that own partitions (owners) change with hysteresis: an owner splits
// into its children past split_at instances and merges into its parent once that parent holds no more than merge_at;
// a leaf that has no owner gets the highest ancestor that holds no other owner and no more than target instances.
// Owners cut the tree: every counted leaf has exactly one owner, itself or an ancestor.
//
// place() is the demo's rule on its own, without state, for records written again every build (GPU-written records).
class PTLASZones {
public:
	static constexpr uint32_t LEVELS = 12;
	static constexpr uint64_t NO_NODE = UINT64_MAX;
	static constexpr uint32_t NO_VALUE = UINT32_MAX;

	// A node: level in bits 60-63, x and z (signed, in node units) in bits 30-59 and 0-29.
	static uint64_t node(uint32_t p_level, int64_t p_x, int64_t p_z) {
		return (uint64_t(p_level) << 60) | ((uint64_t(p_x) & 0x3FFFFFFFull) << 30) | (uint64_t(p_z) & 0x3FFFFFFFull);
	}
	static uint32_t node_level(uint64_t p_node) { return uint32_t(p_node >> 60); }
	static int64_t node_x(uint64_t p_node) { return _sign_extend((p_node >> 30) & 0x3FFFFFFFull); }
	static int64_t node_z(uint64_t p_node) { return _sign_extend(p_node & 0x3FFFFFFFull); }
	static uint64_t node_parent(uint64_t p_node) {
		// Arithmetic shifts: floor division, so negative coordinates nest too.
		return node(node_level(p_node) + 1, node_x(p_node) >> 1, node_z(p_node) >> 1);
	}
	static uint64_t node_child(uint64_t p_node, uint32_t p_child) {
		return node(node_level(p_node) - 1, node_x(p_node) * 2 + (p_child & 1), node_z(p_node) * 2 + (p_child >> 1));
	}

	real_t leaf_size = 16;
	uint32_t target = 1024;
	uint32_t split_at = 2048;
	uint32_t merge_at = 512;

	void reset(real_t p_leaf_size, uint32_t p_target, uint32_t p_split_at, uint32_t p_merge_at) {
		leaf_size = p_leaf_size;
		target = p_target;
		split_at = MAX(p_split_at, p_target);
		merge_at = MIN(p_merge_at, p_target);
		clear();
	}
	void clear() {
		counts.clear();
		owners.clear();
		owners_below.clear();
		orphans.clear();
		dirty.clear();
	}

	uint64_t leaf_at(const Vector3 &p_position) const {
		return node(0, int64_t(Math::floor(p_position.x / leaf_size)), int64_t(Math::floor(p_position.z / leaf_size)));
	}
	// The node's corner (lowest x and z) in world space, y = 0.
	Vector3 node_corner(uint64_t p_node) const {
		const real_t size = leaf_size * real_t(1ull << node_level(p_node));
		return Vector3(real_t(node_x(p_node)) * size, 0, real_t(node_z(p_node)) * size);
	}
	uint32_t count(uint64_t p_node) const {
		const uint32_t *found = counts.getptr(p_node);
		return found ? *found : 0;
	}

	void add(uint64_t p_leaf) {
		for (uint64_t n = p_leaf;; n = node_parent(n)) {
			counts[n]++;
			if (node_level(n) + 1 == LEVELS) {
				break;
			}
		}
		const uint64_t owner = owner_of(p_leaf);
		if (owner == NO_NODE) {
			orphans.push_back(p_leaf);
		} else {
			dirty.push_back(owner);
		}
	}
	void remove(uint64_t p_leaf) {
		const uint64_t owner = owner_of(p_leaf);
		for (uint64_t n = p_leaf;; n = node_parent(n)) {
			uint32_t *found = counts.getptr(n);
			ERR_FAIL_NULL(found);
			if (--*found == 0) {
				counts.erase(n);
			}
			if (node_level(n) + 1 == LEVELS) {
				break;
			}
		}
		if (owner != NO_NODE) {
			dirty.push_back(owner);
		}
	}

	// The owner of p_leaf: itself or the ancestor that owns it, NO_NODE when it has none yet (before settle()).
	uint64_t owner_of(uint64_t p_leaf) const {
		for (uint64_t n = p_leaf;; n = node_parent(n)) {
			if (owners.has(n)) {
				return n;
			}
			if (node_level(n) + 1 == LEVELS) {
				return NO_NODE;
			}
		}
	}
	// The value the caller gave the owner of p_leaf (its partition), NO_VALUE when none.
	uint32_t value_of(uint64_t p_leaf) const {
		const uint64_t owner = owner_of(p_leaf);
		return owner == NO_NODE ? NO_VALUE : owners.get(owner);
	}
	void set_value(uint64_t p_owner, uint32_t p_value) { owners[p_owner] = p_value; }
	const HashMap<uint64_t, uint32_t> &get_owners() const { return owners; }

	// Brings the owners in line with the counts after add() and remove(). Owners it takes away go in r_removed with
	// the values they had (the caller frees their partitions and places their instances again); new owners, valued
	// NO_VALUE, in r_created (some of them may be gone again by the end: check get_owners()).
	void settle(LocalVector<uint64_t> &r_removed, LocalVector<uint32_t> &r_removed_values, LocalVector<uint64_t> &r_created) {
		for (const uint64_t leaf : orphans) {
			if (count(leaf) == 0 || owner_of(leaf) != NO_NODE) {
				continue;
			}
			uint64_t owner = leaf;
			while (node_level(owner) + 1 < LEVELS) {
				const uint64_t parent = node_parent(owner);
				if (_owners_below(parent) != 0 || count(parent) > target) {
					break;
				}
				owner = parent;
			}
			_create(owner, r_created);
		}
		orphans.clear();
		for (uint32_t i = 0; i < dirty.size(); i++) {
			const uint64_t owner = dirty[i];
			if (!owners.has(owner)) {
				continue;
			}
			const uint32_t n = count(owner);
			if (n == 0) {
				_destroy(owner, r_removed, r_removed_values);
				_try_merge(owner, r_removed, r_removed_values, r_created);
			} else if (n > split_at && node_level(owner) > 0) {
				_destroy(owner, r_removed, r_removed_values);
				for (uint32_t c = 0; c < 4; c++) {
					const uint64_t child = node_child(owner, c);
					if (count(child) > 0) {
						_create(child, r_created);
						dirty.push_back(child);
					}
				}
			} else {
				_try_merge(owner, r_removed, r_removed_values, r_created);
			}
		}
		dirty.clear();
	}

	// The demo's rule for one build's records, without hysteresis: per group (its leaf, its record count), the
	// highest node that holds no more than target records, or its leaf. r_nodes[i] for p_leaves[i].
	void place(Span<uint64_t> p_leaves, Span<uint32_t> p_counts, LocalVector<uint64_t> &r_nodes) const {
		thread_local HashMap<uint64_t, uint32_t> sums;
		sums.clear();
		for (uint32_t i = 0; i < p_leaves.size(); i++) {
			for (uint64_t n = p_leaves[i];; n = node_parent(n)) {
				sums[n] += p_counts[i];
				if (node_level(n) + 1 == LEVELS) {
					break;
				}
			}
		}
		r_nodes.resize(p_leaves.size());
		for (uint32_t i = 0; i < p_leaves.size(); i++) {
			// From the top down: the first node that fits.
			uint64_t chain[LEVELS];
			uint64_t n = p_leaves[i];
			for (uint32_t l = 0; l < LEVELS; l++) {
				chain[l] = n;
				n = l + 1 < LEVELS ? node_parent(n) : n;
			}
			r_nodes[i] = chain[0];
			for (int32_t l = LEVELS - 1; l >= 0; l--) {
				if (sums[chain[l]] <= target) {
					r_nodes[i] = chain[l];
					break;
				}
			}
		}
	}

private:
	HashMap<uint64_t, uint32_t> counts; // Counted leaves under each node, every level; no entry when 0.
	HashMap<uint64_t, uint32_t> owners; // Owner node -> the caller's value.
	HashMap<uint64_t, uint32_t> owners_below; // Owners in each node's subtree, itself included; no entry when 0.
	LocalVector<uint64_t> orphans; // Leaves added with no owner.
	LocalVector<uint64_t> dirty; // Owners whose counts changed.

	static int64_t _sign_extend(uint64_t p_value) {
		return int64_t(p_value << 34) >> 34;
	}
	uint32_t _owners_below(uint64_t p_node) const {
		const uint32_t *found = owners_below.getptr(p_node);
		return found ? *found : 0;
	}
	void _note_owner(uint64_t p_node, int32_t p_delta) {
		for (uint64_t n = p_node;; n = node_parent(n)) {
			uint32_t &below = owners_below[n];
			below = uint32_t(int32_t(below) + p_delta);
			if (below == 0) {
				owners_below.erase(n);
			}
			if (node_level(n) + 1 == LEVELS) {
				break;
			}
		}
	}
	void _create(uint64_t p_node, LocalVector<uint64_t> &r_created) {
		owners.insert(p_node, NO_VALUE);
		_note_owner(p_node, 1);
		r_created.push_back(p_node);
	}
	void _destroy(uint64_t p_node, LocalVector<uint64_t> &r_removed, LocalVector<uint32_t> &r_removed_values) {
		const uint32_t value = owners[p_node];
		owners.erase(p_node);
		_note_owner(p_node, -1);
		if (value != NO_VALUE) {
			r_removed.push_back(p_node);
			r_removed_values.push_back(value);
		}
	}
	// Merges the owners under p_owner's ancestors into the highest one that holds no more than merge_at.
	void _try_merge(uint64_t p_owner, LocalVector<uint64_t> &r_removed, LocalVector<uint32_t> &r_removed_values, LocalVector<uint64_t> &r_created) {
		uint64_t top = NO_NODE;
		for (uint64_t n = p_owner; node_level(n) + 1 < LEVELS;) {
			n = node_parent(n);
			if (count(n) > merge_at || owners.has(n)) {
				break;
			}
			// Worth it only where it takes more than one owner.
			if (_owners_below(n) > 1) {
				top = n;
			}
		}
		if (top == NO_NODE) {
			return;
		}
		thread_local LocalVector<uint64_t> stack;
		stack.clear();
		stack.push_back(top);
		while (!stack.is_empty()) {
			const uint64_t n = stack[stack.size() - 1];
			stack.resize(stack.size() - 1);
			if (owners.has(n)) {
				_destroy(n, r_removed, r_removed_values);
				continue;
			}
			if (node_level(n) == 0 || _owners_below(n) == 0) {
				continue;
			}
			for (uint32_t c = 0; c < 4; c++) {
				const uint64_t child = node_child(n, c);
				if (_owners_below(child) > 0) {
					stack.push_back(child);
				}
			}
		}
		_create(top, r_created);
	}
};
