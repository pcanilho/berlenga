/**************************************************************************/
/*  test_rendering_device_ptlas_zones.cpp                                 */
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

TEST_FORCE_LINK(test_rendering_device_ptlas_zones)

#include "core/math/random_pcg.h"
#include "servers/rendering/rendering_device_ptlas_zones.h"

namespace TestRenderingDevicePTLASZones {

// The zones' owners as a partitioned TLAS keeps them: values handed out on settle, taken back when removed.
struct Harness {
	PTLASZones zones;
	LocalVector<uint64_t> leaves; // Per instance, its leaf; NO_NODE when removed.
	uint32_t next_value = 0;
	uint32_t removed_owners = 0;

	void settle() {
		LocalVector<uint64_t> removed;
		LocalVector<uint32_t> removed_values;
		LocalVector<uint64_t> created;
		zones.settle(removed, removed_values, created);
		removed_owners += removed.size();
		for (const uint64_t node : created) {
			if (zones.get_owners().has(node) && zones.get_owners()[node] == PTLASZones::NO_VALUE) {
				zones.set_value(node, next_value++);
			}
		}
	}
	uint32_t add(const Vector3 &p_position) {
		const uint64_t leaf = zones.leaf_at(p_position);
		zones.add(leaf);
		leaves.push_back(leaf);
		return leaves.size() - 1;
	}
	void remove(uint32_t p_instance) {
		zones.remove(leaves[p_instance]);
		leaves[p_instance] = PTLASZones::NO_NODE;
	}

	// The cut: one owner per counted leaf; owners counted, not past split_at unless leaves; counts add up.
	bool valid() const {
		HashMap<uint64_t, uint32_t> owned;
		for (const uint64_t leaf : leaves) {
			if (leaf == PTLASZones::NO_NODE) {
				continue;
			}
			uint32_t found = 0;
			uint64_t owner = PTLASZones::NO_NODE;
			for (uint64_t n = leaf;; n = PTLASZones::node_parent(n)) {
				if (zones.get_owners().has(n)) {
					found++;
					owner = n;
				}
				if (PTLASZones::node_level(n) + 1 == PTLASZones::LEVELS) {
					break;
				}
			}
			if (found != 1 || zones.owner_of(leaf) != owner) {
				return false;
			}
			owned[owner]++;
		}
		for (const KeyValue<uint64_t, uint32_t> &owner : zones.get_owners()) {
			const uint32_t *n = owned.getptr(owner.key);
			if (!n || *n != zones.count(owner.key)) {
				return false;
			}
			if (PTLASZones::node_level(owner.key) > 0 && *n > zones.split_at) {
				return false;
			}
		}
		return true;
	}
};

TEST_CASE("[PTLASZones] Nodes nest, negative coordinates too") {
	const uint64_t leaf = PTLASZones::node(0, -3, 5);
	CHECK(PTLASZones::node_x(leaf) == -3);
	CHECK(PTLASZones::node_z(leaf) == 5);
	const uint64_t parent = PTLASZones::node_parent(leaf);
	CHECK(PTLASZones::node_level(parent) == 1);
	CHECK(PTLASZones::node_x(parent) == -2); // Floor of -3 / 2.
	CHECK(PTLASZones::node_z(parent) == 2);
	bool child_found = false;
	for (uint32_t c = 0; c < 4; c++) {
		child_found = child_found || PTLASZones::node_child(parent, c) == leaf;
	}
	CHECK(child_found);

	PTLASZones zones;
	zones.reset(16, 1024, 2048, 512);
	CHECK(zones.leaf_at(Vector3(-0.5, 0, 31.9)) == PTLASZones::node(0, -1, 1));
	CHECK(zones.node_corner(PTLASZones::node(2, -1, 1)) == Vector3(-64, 0, 64));
}

TEST_CASE("[PTLASZones] Sparse ground gets one large partition, dense ground small ones") {
	Harness h;
	h.zones.reset(16, 1024, 2048, 512);
	RandomPCG rng(7);
	// 500 instances over 2 km: one owner holds them all.
	for (int i = 0; i < 500; i++) {
		h.add(Vector3(rng.randf() * 2000, 0, rng.randf() * 2000));
	}
	h.settle();
	CHECK(h.valid());
	CHECK(h.zones.get_owners().size() == 1);

	// 20000 more in a 200 m square: split until every owner holds at most 2048.
	for (int i = 0; i < 20000; i++) {
		h.add(Vector3(500 + rng.randf() * 200, 0, 500 + rng.randf() * 200));
	}
	h.settle();
	CHECK(h.valid());
	CHECK(h.zones.get_owners().size() >= 10);
	uint32_t largest = 0;
	for (const KeyValue<uint64_t, uint32_t> &owner : h.zones.get_owners()) {
		largest = MAX(largest, h.zones.count(owner.key));
	}
	CHECK(largest <= 2048);
}

TEST_CASE("[PTLASZones] Owners merge back once their parent holds little, with hysteresis") {
	Harness h;
	h.zones.reset(16, 1024, 2048, 512);
	RandomPCG rng(11);
	LocalVector<uint32_t> dense;
	for (int i = 0; i < 6000; i++) {
		dense.push_back(h.add(Vector3(rng.randf() * 256, 0, rng.randf() * 256)));
	}
	h.settle();
	CHECK(h.valid());
	const uint32_t split_owners = h.zones.get_owners().size();
	CHECK(split_owners > 1);

	// Owners start at the highest zone of at most 1024 (64 m here, under 128 m zones of ~1500). Down to 3600: those
	// parents hold ~900, above merge_at, so the owners stay (no churn).
	const uint32_t removed_before = h.removed_owners;
	for (uint32_t i = 0; i < 2400; i++) {
		h.remove(dense[i]);
	}
	h.settle();
	CHECK(h.valid());
	CHECK(h.removed_owners == removed_before);
	CHECK(h.zones.get_owners().size() == split_owners);

	// Down to 300: they merge into one.
	for (uint32_t i = 2400; i < 5700; i++) {
		h.remove(dense[i]);
	}
	h.settle();
	CHECK(h.valid());
	CHECK(h.zones.get_owners().size() == 1);

	// All gone: no owners.
	for (uint32_t i = 5700; i < 6000; i++) {
		h.remove(dense[i]);
	}
	h.settle();
	CHECK(h.zones.get_owners().is_empty());
}

TEST_CASE("[PTLASZones] Random moves keep the cut whole") {
	Harness h;
	h.zones.reset(8, 256, 512, 128);
	RandomPCG rng(3);
	LocalVector<uint32_t> live;
	for (int i = 0; i < 4000; i++) {
		live.push_back(h.add(Vector3(rng.randf() * 1000 - 500, 0, rng.randf() * 1000 - 500)));
	}
	h.settle();
	CHECK(h.valid());
	for (int round = 0; round < 50; round++) {
		for (int i = 0; i < 200; i++) {
			const uint32_t pick = rng.rand() % live.size();
			h.remove(live[pick]);
			// Clustered near a moving point, so zones split and merge.
			const real_t cx = Math::sin(real_t(round) * 0.3) * 400;
			live[pick] = h.add(Vector3(cx + rng.randf() * 60, 0, rng.randf() * 60 - 30));
		}
		h.settle();
		if (!h.valid()) {
			FAIL("The cut broke in round ", round, ".");
		}
	}
}

TEST_CASE("[PTLASZones] place() takes the highest zone that fits, per build") {
	PTLASZones zones;
	zones.reset(16, 1024, 2048, 512);
	LocalVector<uint64_t> leaves;
	LocalVector<uint32_t> counts;
	// Two groups side by side under 1024 together, one far away and one too big for any zone but its leaf.
	leaves.push_back(zones.leaf_at(Vector3(1, 0, 1)));
	counts.push_back(300);
	leaves.push_back(zones.leaf_at(Vector3(20, 0, 1)));
	counts.push_back(400);
	leaves.push_back(zones.leaf_at(Vector3(40000, 0, 1)));
	counts.push_back(100);
	leaves.push_back(zones.leaf_at(Vector3(-5000, 0, 1)));
	counts.push_back(5000);
	LocalVector<uint64_t> placed;
	zones.place(Span<uint64_t>(leaves.ptr(), leaves.size()), Span<uint32_t>(counts.ptr(), counts.size()), placed);
	REQUIRE(placed.size() == 4);
	CHECK(placed[0] == placed[1]);
	CHECK(placed[2] != placed[0]);
	CHECK(placed[3] == leaves[3]);
}

} // namespace TestRenderingDevicePTLASZones
