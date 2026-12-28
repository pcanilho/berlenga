/**************************************************************************/
/*  test_geometry_page_residency.cpp                                      */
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

TEST_FORCE_LINK(test_geometry_page_residency)

#include "core/math/random_pcg.h"
#include "servers/rendering/storage/geometry_page_residency.h"

namespace TestGeometryPageResidency {

static GeometryPageResidency::Settings make_settings(uint32_t p_slots, uint32_t p_max_loads = 64, uint32_t p_min_age = 2) {
	GeometryPageResidency::Settings settings;
	settings.slot_count = p_slots;
	settings.max_loads_per_frame = p_max_loads;
	settings.min_age_frames = p_min_age;
	return settings;
}

// A binary tree of pages: page i's parent is (i - 1) / 2, page 0 has only root parents.
static uint32_t add_tree(GeometryPageResidency &r_residency, uint32_t p_page_count) {
	LocalVector<uint32_t> offsets;
	LocalVector<uint32_t> parents;
	offsets.push_back(0);
	for (uint32_t i = 0; i < p_page_count; i++) {
		if (i > 0) {
			parents.push_back((i - 1) / 2);
		}
		offsets.push_back(parents.size());
	}
	return r_residency.add_surface(p_page_count, offsets.ptr(), parents.ptr());
}

// Every resident page's parents are resident (nothing is ever drawn from a page whose coarser data is missing).
static bool parents_resident(const GeometryPageResidency &p_residency, uint32_t p_surface, uint32_t p_page_count) {
	for (uint32_t i = 1; i < p_page_count; i++) {
		if (p_residency.is_resident(p_surface, i) && !p_residency.is_resident(p_surface, (i - 1) / 2)) {
			return false;
		}
	}
	return true;
}

TEST_CASE("[GeometryPageResidency] Parents load before children, in the same plan") {
	GeometryPageResidency residency;
	residency.configure(make_settings(16));
	const uint32_t surface = add_tree(residency, 15);

	residency.begin_frame(1);
	residency.request(surface, 9, 5.0f); // Path 0 -> 1 -> 4 -> 9.
	const GeometryPageResidency::Plan plan = residency.plan();
	REQUIRE(plan.loads.size() == 4);
	CHECK(plan.loads[0].page == 0);
	CHECK(plan.loads[1].page == 1);
	CHECK(plan.loads[2].page == 4);
	CHECK(plan.loads[3].page == 9);
	CHECK(plan.waiting == 0);
	CHECK(plan.evictions.is_empty());
	CHECK(parents_resident(residency, surface, 15));
}

TEST_CASE("[GeometryPageResidency] Per-frame cap leaves the rest waiting, most urgent first") {
	GeometryPageResidency residency;
	residency.configure(make_settings(16, 2));
	const uint32_t surface = add_tree(residency, 3);

	residency.begin_frame(1);
	residency.request(surface, 0, 1.0f);
	residency.request(surface, 2, 9.0f);
	residency.request(surface, 1, 3.0f);
	GeometryPageResidency::Plan plan = residency.plan();
	REQUIRE(plan.loads.size() == 2);
	CHECK(plan.loads[0].page == 0); // Raised to 9 by its child, coarser.
	CHECK(plan.loads[1].page == 2);
	CHECK(plan.waiting == 1);

	residency.begin_frame(2);
	residency.request(surface, 1, 3.0f);
	plan = residency.plan();
	REQUIRE(plan.loads.size() == 1);
	CHECK(plan.loads[0].page == 1);
}

TEST_CASE("[GeometryPageResidency] Full pool evicts the oldest leaf, never a parent of a resident page") {
	GeometryPageResidency residency;
	residency.configure(make_settings(3, 64, 2));
	const uint32_t surface = add_tree(residency, 7);

	residency.begin_frame(1);
	residency.request(surface, 3, 1.0f); // 0, 1, 3.
	GeometryPageResidency::Plan plan = residency.plan();
	CHECK(plan.loads.size() == 3);

	// Ten frames later page 4 (child of 1) is wanted: 3 is the only page nothing depends on.
	residency.begin_frame(11);
	residency.request(surface, 4, 1.0f);
	plan = residency.plan();
	REQUIRE(plan.evictions.size() == 1);
	CHECK(plan.evictions[0].page == 3);
	REQUIRE(plan.loads.size() == 1);
	CHECK(plan.loads[0].page == 4);
	CHECK(plan.loads[0].slot == plan.evictions[0].slot);
	CHECK(parents_resident(residency, surface, 7));
}

TEST_CASE("[GeometryPageResidency] A load never evicts its own parent, even with no minimum age") {
	GeometryPageResidency residency;
	residency.configure(make_settings(4, 64, 0));
	const uint32_t surface = add_tree(residency, 7);

	residency.begin_frame(1);
	residency.request(surface, 5, 1.0f); // 0, 2, 5; one slot left.
	GeometryPageResidency::Plan plan = residency.plan();
	CHECK(plan.loads.size() == 3);

	// Page 3 needs 1 (takes the free slot) and then a slot for itself. 5 is still wanted, so the only page
	// with nothing resident under it is 1, loaded a moment ago: evicting it would leave 3 without its parent.
	residency.begin_frame(2);
	residency.request(surface, 3, 1.0f);
	residency.request(surface, 5, 0.5f);
	plan = residency.plan();
	CHECK(plan.evictions.is_empty());
	REQUIRE(plan.loads.size() == 1);
	CHECK(plan.loads[0].page == 1);
	CHECK(plan.waiting == 1);
	CHECK(residency.is_resident(surface, 1));
	CHECK_FALSE(residency.is_resident(surface, 3));
	CHECK(parents_resident(residency, surface, 7));

	// Next frame 5 is no longer wanted: it goes, and 3 loads under its resident parent.
	residency.begin_frame(3);
	residency.request(surface, 3, 1.0f);
	plan = residency.plan();
	REQUIRE(plan.evictions.size() == 1);
	CHECK(plan.evictions[0].page == 5);
	REQUIRE(plan.loads.size() == 1);
	CHECK(plan.loads[0].page == 3);
	CHECK(parents_resident(residency, surface, 7));
}

TEST_CASE("[GeometryPageResidency] Pages in use are kept; the request waits and detail scales") {
	GeometryPageResidency residency;
	residency.configure(make_settings(3, 64, 4));
	const uint32_t surface = add_tree(residency, 7);

	residency.begin_frame(1);
	residency.request(surface, 3, 1.0f);
	residency.plan();

	for (uint64_t f = 2; f < 40; f++) {
		residency.begin_frame(f);
		residency.touch(surface, 3); // Drawn every frame.
		residency.request(surface, 5, 1.0f); // Needs 2, then 5: no room.
		const GeometryPageResidency::Plan plan = residency.plan();
		CHECK(plan.loads.is_empty());
		CHECK(plan.evictions.is_empty());
		CHECK(plan.waiting == 2);
	}
	CHECK(residency.quality_scale() > 1.5f);
	CHECK(residency.is_resident(surface, 3));

	// Demand drops: the scale comes back to 1.
	for (uint64_t f = 40; f < 200; f++) {
		residency.begin_frame(f);
		residency.plan();
	}
	CHECK(residency.quality_scale() == doctest::Approx(1.0f));
}

TEST_CASE("[GeometryPageResidency] Pages above the drawn ones count as used, so a full pool lowers the detail") {
	GeometryPageResidency residency;
	residency.configure(make_settings(15, 64, 4));
	const uint32_t surface = add_tree(residency, 63);
	const uint32_t drawn[] = { 31, 62, 47 }; // With the pages above them: 15.

	residency.begin_frame(1);
	for (uint32_t page : drawn) {
		residency.request(surface, page, 1.0f);
	}
	CHECK(residency.plan().loads.size() == 15);

	for (uint64_t f = 2; f < 80; f++) {
		residency.begin_frame(f);
		for (uint32_t page : drawn) {
			residency.touch(surface, page); // Only the finest pages are drawn; the 12 above them stay for them.
		}
		residency.request(surface, 55, 1.0f); // Needs 13, 27 and 55: no room.
		const GeometryPageResidency::Plan plan = residency.plan();
		CHECK(plan.loads.is_empty());
		CHECK(plan.evictions.is_empty());
		CHECK(plan.waiting == 3);
	}
	CHECK(residency.get_stats().working_set == 18);
	CHECK(residency.quality_scale() > 3.0f);
}

TEST_CASE("[GeometryPageResidency] Removing a surface frees its slots") {
	GeometryPageResidency residency;
	residency.configure(make_settings(4));
	const uint32_t a = add_tree(residency, 3);
	const uint32_t b = add_tree(residency, 3);

	residency.begin_frame(1);
	residency.request(a, 1, 1.0f);
	residency.request(a, 2, 1.0f);
	residency.request(b, 0, 1.0f);
	CHECK(residency.plan().loads.size() == 4);

	LocalVector<uint32_t> freed;
	residency.remove_surface(a, &freed);
	CHECK(freed.size() == 3);
	CHECK(residency.get_stats().resident == 1);

	residency.begin_frame(2);
	residency.request(b, 2, 1.0f);
	residency.request(b, 1, 1.0f);
	const GeometryPageResidency::Plan plan = residency.plan();
	CHECK(plan.loads.size() == 2);
	CHECK(plan.evictions.is_empty());
}

TEST_CASE("[GeometryPageResidency] Random demand never breaks the pool's rules and settles for a still view") {
	GeometryPageResidency residency;
	residency.configure(make_settings(40, 8, 3));
	const uint32_t page_count = 63;
	const uint32_t a = add_tree(residency, page_count);
	const uint32_t b = add_tree(residency, page_count);

	RandomPCG rng(1234);
	for (uint64_t f = 1; f <= 400; f++) {
		residency.begin_frame(f);
		const uint32_t surface = (f / 50) % 2 ? a : b; // The view moves between the two every 50 frames.
		for (int i = 0; i < 6; i++) {
			const uint32_t page = rng.rand() % page_count;
			residency.request(surface, page, rng.randf() * 10.0f);
		}
		const GeometryPageResidency::Plan plan = residency.plan();
		CHECK(plan.loads.size() <= 8);
		CHECK(residency.get_stats().resident <= 40);
		CHECK(parents_resident(residency, a, page_count));
		CHECK(parents_resident(residency, b, page_count));
	}

	// A still view asking for the same 10 pages settles: no traffic once they are in.
	const uint32_t want[] = { 31, 40, 47, 52, 60, 33, 18, 22, 3, 5 };
	uint64_t f = 401;
	for (; f < 440; f++) {
		residency.begin_frame(f);
		for (uint32_t page : want) {
			residency.request(a, page, 1.0f);
		}
		residency.plan();
	}
	residency.begin_frame(f);
	for (uint32_t page : want) {
		residency.request(a, page, 1.0f);
	}
	const GeometryPageResidency::Plan plan = residency.plan();
	CHECK(plan.loads.is_empty());
	CHECK(plan.evictions.is_empty());
	for (uint32_t page : want) {
		CHECK(residency.is_resident(a, page));
	}
}

TEST_CASE("[GeometryPageResidency] Under heavy churn a plan never evicts what it loads under, at any minimum age") {
	const uint32_t page_count = 63;
	for (uint32_t min_age : { 0u, 1u, 3u }) {
		GeometryPageResidency residency;
		residency.configure(make_settings(12, 16, min_age));
		const uint32_t a = add_tree(residency, page_count);
		RandomPCG rng(99 + min_age);
		for (uint64_t f = 1; f <= 300; f++) {
			residency.begin_frame(f);
			for (int i = 0; i < 10; i++) {
				residency.request(a, rng.rand() % page_count, rng.randf() * 10.0f);
			}
			const GeometryPageResidency::Plan plan = residency.plan();
			for (const GeometryPageResidency::Load &load : plan.loads) {
				// The parent of every page loaded in this plan must not be evicted by it.
				if (load.page > 0) {
					CHECK(residency.is_resident(a, (load.page - 1) / 2));
					for (const GeometryPageResidency::Eviction &eviction : plan.evictions) {
						CHECK(eviction.page != (load.page - 1) / 2);
					}
				}
			}
			CHECK(parents_resident(residency, a, page_count));
		}
	}
}

} // namespace TestGeometryPageResidency
