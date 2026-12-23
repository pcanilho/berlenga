/**************************************************************************/
/*  test_render_raytracing_scheduler.cpp                                  */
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

TEST_FORCE_LINK(test_render_raytracing_scheduler)

#ifdef RD_ENABLED

#include "core/templates/hash_set.h"
#include "servers/rendering/renderer_rd/forward_clustered/render_raytracing_scheduler.h"

namespace TestRenderRaytracingScheduler {

class MockEstimator : public RTVisibilityEstimator {
public:
	HashMap<uint32_t, float> visibility;
	HashSet<uint32_t> held;
	float default_visibility = 0.5f;

	virtual void begin_frame(const RTSchedulerFrameContext &p_frame) override {}
	virtual float get_visibility(const RTSchedulerItem &p_item) const override {
		const float *value = visibility.getptr(p_item.slot);
		return value ? *value : default_visibility;
	}
	virtual bool should_hold(const RTSchedulerItem &p_item) const override { return held.has(p_item.slot); }
};

static RTSchedulerItem make_item(uint32_t p_slot, uint32_t p_triangles = 100, uint8_t p_gen = 1) {
	RTSchedulerItem item;
	item.slot = p_slot;
	item.gen = p_gen;
	item.triangle_count = p_triangles;
	item.in_frustum = true;
	item.aabb = AABB(Vector3(p_slot * 10.0f, 0, 0), Vector3(1, 1, 1));
	return item;
}

static LocalVector<RTSchedulerItem> make_items(uint32_t p_count, uint32_t p_triangles = 100) {
	LocalVector<RTSchedulerItem> items;
	for (uint32_t i = 0; i < p_count; i++) {
		items.push_back(make_item(i, p_triangles));
	}
	return items;
}

struct Harness {
	RTDynamicScheduler scheduler;
	MockEstimator estimator;
	RTSchedulerFrameContext context;
	LocalVector<RTSchedulerAction> actions;

	const LocalVector<RTSchedulerAction> &run(const LocalVector<RTSchedulerItem> &p_items, uint32_t p_viewport = 0) {
		context.viewport_id = p_viewport;
		scheduler.schedule(estimator, context, p_items, actions);
		return actions;
	}
	const LocalVector<RTSchedulerAction> &frame(const LocalVector<RTSchedulerItem> &p_items) {
		context.frame++;
		scheduler.begin_frame(context.frame);
		return run(p_items);
	}
};

static uint32_t count_actions(const LocalVector<RTSchedulerAction> &p_actions, RTSchedulerAction p_action) {
	uint32_t count = 0;
	for (RTSchedulerAction action : p_actions) {
		count += action == p_action ? 1 : 0;
	}
	return count;
}

TEST_CASE("[RTDynamicScheduler] Every-frame items update each frame outside the budgets, once per frame") {
	Harness h;
	RTSchedulerBudgets budgets;
	budgets.max_operations = 1;
	budgets.build_triangles = 10;
	budgets.update_triangles = 10;
	h.scheduler.set_budgets(budgets);
	LocalVector<RTSchedulerItem> items = make_items(8, 1000);
	for (RTSchedulerItem &item : items) {
		item.every_frame = true;
	}
	h.estimator.held.insert(3); // Out of view: still updated.
	CHECK(count_actions(h.frame(items), RT_SCHEDULER_REBUILD) == 8);
	for (int f = 0; f < 40; f++) {
		CHECK(count_actions(h.frame(items), RT_SCHEDULER_REFIT) == 8);
		CHECK(h.scheduler.get_stats().get_updated() == 0);
		CHECK(h.scheduler.get_stats().every_frame == 8);
		// A second viewport sharing the entries leaves them to the first.
		CHECK(count_actions(h.run(items, 1), RT_SCHEDULER_HOLD) == 8);
	}
}

TEST_CASE("[RTDynamicScheduler] Particle systems rebuild every frame outside the budgets, unless set to refit") {
	Harness h;
	RTSchedulerBudgets budgets;
	budgets.max_operations = 1;
	budgets.build_triangles = 10;
	budgets.update_triangles = 10;
	h.scheduler.set_budgets(budgets);
	LocalVector<RTSchedulerItem> items = make_items(4, 1000);
	for (RTSchedulerItem &item : items) {
		item.particles = true;
	}
	items[3].blas_update = RSE::RT_BLAS_UPDATE_REFIT; // Asked to refit: scheduled as any other item.
	h.estimator.held.insert(2); // Out of view: still rebuilt.
	h.frame(items);
	for (int f = 0; f < 10; f++) {
		const LocalVector<RTSchedulerAction> &actions = h.frame(items);
		CHECK(actions[0] == RT_SCHEDULER_REBUILD);
		CHECK(actions[1] == RT_SCHEDULER_REBUILD);
		CHECK(actions[2] == RT_SCHEDULER_REBUILD);
		CHECK(actions[3] != RT_SCHEDULER_REBUILD);
		CHECK(h.scheduler.get_stats().every_frame == 3);
		CHECK(h.scheduler.get_stats().builds == 0);
	}
	CHECK(rt_particles_rebuild_every_frame(true, RSE::RT_BLAS_UPDATE_AUTO));
	CHECK(rt_particles_rebuild_every_frame(true, RSE::RT_BLAS_UPDATE_REBUILD));
	CHECK_FALSE(rt_particles_rebuild_every_frame(true, RSE::RT_BLAS_UPDATE_REFIT));
	CHECK_FALSE(rt_particles_rebuild_every_frame(false, RSE::RT_BLAS_UPDATE_AUTO));

	const Vector3 emitter(1, 2, 3);
	CHECK(Math::is_nan(rt_particles_dead_position(true, false, emitter).x));
	CHECK(rt_particles_dead_position(true, true, emitter) == emitter);
	CHECK(rt_particles_dead_position(false, false, emitter) == emitter);
}

TEST_CASE("[RTDynamicScheduler] Only held builds count as unbuilt; items held past the staleness bound as overdue") {
	Harness h;
	RTSchedulerBudgets budgets;
	budgets.max_operations = 1;
	budgets.max_stale_frames = 1000;
	h.scheduler.set_budgets(budgets);
	const LocalVector<RTSchedulerItem> items = make_items(6);
	h.frame(items); // One build a frame: five of the six new items are held.
	CHECK(h.scheduler.get_stats().unbuilt == 5);
	for (int f = 0; f < 5; f++) {
		h.frame(items);
	}
	CHECK(h.scheduler.get_stats().unbuilt == 0);
	// All built, one update a frame: five held in turn, within the bound; out of view, held too. Neither waits.
	for (int f = 0; f < 3; f++) {
		h.frame(items);
		CHECK(h.scheduler.get_stats().held == 5);
		CHECK(h.scheduler.get_stats().unbuilt == 0);
		CHECK(h.scheduler.get_stats().overdue == 0);
	}
	h.estimator.held.insert(4);
	h.frame(items);
	CHECK(h.scheduler.get_stats().unbuilt == 0);
	CHECK(h.scheduler.get_stats().overdue == 0);
	// A bound of two frames with six items and one update a frame: some are held past it.
	budgets.max_stale_frames = 2;
	h.scheduler.set_budgets(budgets);
	uint32_t overdue = 0;
	for (int f = 0; f < 6; f++) {
		h.frame(items);
		overdue += h.scheduler.get_stats().overdue;
		CHECK(h.scheduler.get_stats().unbuilt == 0);
	}
	CHECK(overdue > 0);
}

TEST_CASE("[RTDynamicScheduler] New items build, then one in every rebuild_interval_frames updates is a rebuild") {
	Harness h;
	RTSchedulerBudgets budgets;
	budgets.rebuild_interval_frames = 3;
	h.scheduler.set_budgets(budgets);
	const LocalVector<RTSchedulerItem> items = make_items(2);
	CHECK(count_actions(h.frame(items), RT_SCHEDULER_REBUILD) == 2);
	const uint64_t build_frame = h.context.frame;

	LocalVector<uint64_t> rebuild_frames[2];
	for (uint32_t f = 0; f < 12; f++) {
		const LocalVector<RTSchedulerAction> &actions = h.frame(items);
		CHECK(count_actions(actions, RT_SCHEDULER_HOLD) == 0);
		for (uint32_t i = 0; i < 2; i++) {
			if (actions[i] == RT_SCHEDULER_REBUILD) {
				rebuild_frames[i].push_back(h.context.frame);
			}
		}
	}
	for (uint32_t i = 0; i < 2; i++) {
		REQUIRE(rebuild_frames[i].size() >= 2);
		CHECK_MESSAGE(rebuild_frames[i][0] >= build_frame + 3, "No periodic rebuild within an interval of the first build.");
		for (uint32_t k = 1; k < rebuild_frames[i].size(); k++) {
			CHECK_MESSAGE(rebuild_frames[i][k] - rebuild_frames[i][k - 1] == 3, "Updated every frame, an item rebuilds every rebuild_interval_frames frames.");
		}
	}
}

TEST_CASE("[RTDynamicScheduler] Periodic rebuilds of items created together are staggered") {
	Harness h;
	RTSchedulerBudgets budgets;
	budgets.rebuild_interval_frames = 4;
	h.scheduler.set_budgets(budgets);
	const LocalVector<RTSchedulerItem> items = make_items(400);
	CHECK(count_actions(h.frame(items), RT_SCHEDULER_REBUILD) == 400);

	for (uint32_t f = 0; f < 3; f++) {
		CHECK_MESSAGE(count_actions(h.frame(items), RT_SCHEDULER_REFIT) == 400, "No periodic rebuild within an interval of the first build.");
	}
	HashSet<uint32_t> rebuilt;
	for (uint32_t f = 0; f < 4; f++) {
		const LocalVector<RTSchedulerAction> &actions = h.frame(items);
		const uint32_t frame_rebuilds = count_actions(actions, RT_SCHEDULER_REBUILD);
		CHECK_MESSAGE(frame_rebuilds >= 95, vformat("%d rebuilds on one frame.", frame_rebuilds));
		CHECK(frame_rebuilds <= 105);
		CHECK(count_actions(actions, RT_SCHEDULER_HOLD) == 0);
		for (uint32_t i = 0; i < actions.size(); i++) {
			if (actions[i] == RT_SCHEDULER_REBUILD) {
				rebuilt.insert(i);
			}
		}
	}
	CHECK_MESSAGE(rebuilt.size() == 400, "Every item gets its periodic rebuild within one interval.");
}

TEST_CASE("[RTDynamicScheduler] Rebuilds stay steady when max_operations can't update every item") {
	Harness h;
	const LocalVector<RTSchedulerItem> items = make_items(5000);
	for (uint32_t i = 0; i < items.size(); i++) {
		h.estimator.visibility[i] = float((i * 7919) % 1000) / 1000.0f;
	}
	for (uint32_t f = 0; f < 40; f++) {
		h.frame(items); // Initial builds take three frames, then periodic rebuilds ramp up.
	}
	uint32_t min_rebuilds = UINT32_MAX;
	uint32_t max_rebuilds = 0;
	for (uint32_t f = 0; f < 16; f++) {
		const uint32_t rebuilds = count_actions(h.frame(items), RT_SCHEDULER_REBUILD);
		min_rebuilds = MIN(min_rebuilds, rebuilds);
		max_rebuilds = MAX(max_rebuilds, rebuilds);
	}
	CHECK_MESSAGE(max_rebuilds - min_rebuilds < max_rebuilds / 4, vformat("Rebuilds per frame swing between %d and %d.", min_rebuilds, max_rebuilds));
}

static LocalVector<RTSchedulerItem> make_items_with(uint32_t p_count, RSE::RTBlasUpdate p_update, uint32_t p_triangles = 100) {
	LocalVector<RTSchedulerItem> items = make_items(p_count, p_triangles);
	for (RTSchedulerItem &item : items) {
		item.blas_update = p_update;
	}
	return items;
}

TEST_CASE("[RTDynamicScheduler] Refit-only items never rebuild after their first build") {
	Harness h;
	LocalVector<RTSchedulerItem> items = make_items_with(4, RSE::RT_BLAS_UPDATE_REFIT);
	CHECK(count_actions(h.frame(items), RT_SCHEDULER_REBUILD) == 4);
	for (uint32_t f = 0; f < 12; f++) {
		CHECK(count_actions(h.frame(items), RT_SCHEDULER_REFIT) == 4);
	}
	items[0].needs_build = true;
	CHECK_MESSAGE(h.frame(items)[0] == RT_SCHEDULER_REBUILD, "Structure changes still build.");
}

TEST_CASE("[RTDynamicScheduler] Rebuild-only items never refit") {
	SUBCASE("every update is a rebuild") {
		Harness h;
		const LocalVector<RTSchedulerItem> items = make_items_with(4, RSE::RT_BLAS_UPDATE_REBUILD);
		for (uint32_t f = 0; f < 8; f++) {
			CHECK(count_actions(h.frame(items), RT_SCHEDULER_REBUILD) == 4);
		}
	}
	SUBCASE("a spent build budget holds them instead of refitting") {
		Harness h;
		RTSchedulerBudgets budgets;
		budgets.build_triangles = 250;
		h.scheduler.set_budgets(budgets);
		const LocalVector<RTSchedulerItem> items = make_items_with(4, RSE::RT_BLAS_UPDATE_REBUILD);
		h.frame(items);
		h.frame(items);
		const LocalVector<RTSchedulerAction> &actions = h.frame(items);
		CHECK(count_actions(actions, RT_SCHEDULER_REBUILD) == 2);
		CHECK(count_actions(actions, RT_SCHEDULER_REFIT) == 0);
		CHECK(h.scheduler.get_stats().budget_limited == 2);
	}
	SUBCASE("one alone over the build budget still rebuilds when it comes first") {
		Harness h;
		RTSchedulerBudgets budgets;
		budgets.build_triangles = 100;
		h.scheduler.set_budgets(budgets);
		h.context.pixels_per_metre = 1000.0f;
		LocalVector<RTSchedulerItem> items = make_items_with(1, RSE::RT_BLAS_UPDATE_REBUILD, 1000);
		for (uint32_t f = 0; f < 3; f++) {
			items[0].aabb.position.x += 0.1f;
			CHECK(h.frame(items)[0] == RT_SCHEDULER_REBUILD);
		}
	}
	SUBCASE("one alone over the build budget rebuilds as often as the budget pays for while its bounds are still") {
		Harness h;
		RTSchedulerBudgets budgets;
		budgets.build_triangles = 100;
		h.scheduler.set_budgets(budgets);
		LocalVector<RTSchedulerItem> items = make_items_with(1, RSE::RT_BLAS_UPDATE_REBUILD, 1000);
		CHECK(h.frame(items)[0] == RT_SCHEDULER_REBUILD);
		for (uint32_t f = 1; f < 10; f++) {
			CHECK(h.frame(items)[0] == RT_SCHEDULER_HOLD);
			CHECK(h.scheduler.get_stats().budget_limited == 0);
			CHECK(h.scheduler.get_stats().overdue == 0);
		}
		CHECK(h.frame(items)[0] == RT_SCHEDULER_REBUILD);
	}
	SUBCASE("one over the build budget rebuilds once it could be a pixel behind on screen") {
		Harness h;
		RTSchedulerBudgets budgets;
		budgets.build_triangles = 100;
		h.scheduler.set_budgets(budgets);
		LocalVector<RTSchedulerItem> items = make_items_with(1, RSE::RT_BLAS_UPDATE_REBUILD, 1000);
		items[0].aabb = AABB(Vector3(-0.5, -0.5, -10.5), Vector3(1, 1, 1));
		// 540 pixels a metre at 1 m, so about 59 at its near side: a turn alone is 2.7 pixels a frame.
		h.context.pixels_per_metre = 540.0f;
		for (uint32_t f = 0; f < 4; f++) {
			CHECK(h.frame(items)[0] == RT_SCHEDULER_REBUILD);
		}
		// Ten times as far, just under a quarter of a pixel a frame.
		items[0].aabb.position.z = -100.5f;
		CHECK(h.frame(items)[0] == RT_SCHEDULER_REBUILD); // It moved there.
		for (uint32_t f = 0; f < 5; f++) {
			CHECK(h.frame(items)[0] == (f == 4 ? RT_SCHEDULER_REBUILD : RT_SCHEDULER_HOLD));
		}
		// Its bounds' own motion counts too.
		items[0].aabb.position.x += 0.2f;
		CHECK(h.frame(items)[0] == RT_SCHEDULER_REBUILD);
		// Out of view only the budget's pace is left.
		items[0].aabb = AABB(Vector3(-0.5, -0.5, 9.5), Vector3(1, 1, 1));
		items[0].in_frustum = false;
		h.frame(items);
		for (uint32_t f = 1; f < 9; f++) {
			items[0].aabb.position.x += 0.01f;
			CHECK(h.frame(items)[0] == RT_SCHEDULER_HOLD);
		}
	}
	SUBCASE("with a known travel, still ones are left alone and first builds don't wait") {
		Harness h;
		RTSchedulerBudgets budgets;
		budgets.build_triangles = 100;
		budgets.max_operations = 2;
		h.scheduler.set_budgets(budgets);
		h.context.pixels_per_metre = 1000.0f;
		LocalVector<RTSchedulerItem> items = make_items_with(4, RSE::RT_BLAS_UPDATE_REBUILD, 1000);
		for (RTSchedulerItem &item : items) {
			item.aabb = AABB(Vector3(-0.5, -0.5, -10.5), Vector3(1, 1, 1));
			item.travel = 0.0;
		}
		// A camera cut to four new heads: none is traced unplaced.
		CHECK(count_actions(h.frame(items), RT_SCHEDULER_REBUILD) == 4);
		CHECK(h.scheduler.get_stats().unbuilt == 0);
		for (uint32_t f = 0; f < 100; f++) {
			CHECK(count_actions(h.frame(items), RT_SCHEDULER_HOLD) == 4);
			CHECK(h.scheduler.get_stats().overdue == 0);
		}
		// Behind others that use up the frame's operations, too.
		LocalVector<RTSchedulerItem> mixed = make_items_with(8, RSE::RT_BLAS_UPDATE_REBUILD, 1000);
		for (uint32_t i = 0; i < 8; i++) {
			mixed[i].slot += 100;
			mixed[i].aabb = AABB(Vector3(-0.5, -0.5, i < 6 ? -2.5 : -50.5), Vector3(1, 1, 1));
			mixed[i].travel = i < 6 ? -1.0 : 0.0;
		}
		const LocalVector<RTSchedulerAction> &first = h.frame(mixed);
		CHECK(first[6] == RT_SCHEDULER_REBUILD);
		CHECK(first[7] == RT_SCHEDULER_REBUILD);
		CHECK(h.scheduler.get_stats().unbuilt > 0);
		// Over a pixel at its near side (about 9.1 m): the next frame.
		items[2].travel += 0.02;
		CHECK(h.frame(items)[2] == RT_SCHEDULER_REBUILD);
		CHECK(h.frame(items)[2] == RT_SCHEDULER_HOLD);
		// Under one: nothing to see, until the moves add up. Out of view (a mirror may show it): at the budget's pace.
		items[2].travel += 0.005;
		for (uint32_t f = 0; f < 50; f++) {
			CHECK(h.frame(items)[2] == RT_SCHEDULER_HOLD);
		}
		items[2].travel += 0.005;
		CHECK(h.frame(items)[2] == RT_SCHEDULER_REBUILD);
		items[2].in_frustum = false;
		items[2].travel += 0.005;
		for (uint32_t f = 1; f <= 10; f++) {
			CHECK(h.frame(items)[2] == (f == 10 ? RT_SCHEDULER_REBUILD : RT_SCHEDULER_HOLD));
		}
	}
	SUBCASE("those over the build budget share it by how far each is behind on screen") {
		Harness h;
		RTSchedulerBudgets budgets;
		budgets.build_triangles = 100;
		h.scheduler.set_budgets(budgets);
		h.context.pixels_per_metre = 1000.0f;
		LocalVector<RTSchedulerItem> items = make_items_with(3, RSE::RT_BLAS_UPDATE_REBUILD, 1000);
		for (uint32_t i = 0; i < 3; i++) {
			items[i].aabb = AABB(Vector3(-0.5, -0.5, i == 0 ? -3.5 : -12.5), Vector3(1, 1, 1));
			items[i].travel = 0.0;
		}
		h.frame(items);
		uint32_t updates[3] = {};
		for (uint32_t f = 0; f < 60; f++) {
			for (RTSchedulerItem &item : items) {
				item.travel += 0.05; // All turn alike.
			}
			const LocalVector<RTSchedulerAction> &actions = h.frame(items);
			CHECK(count_actions(actions, RT_SCHEDULER_REBUILD) == 1);
			for (uint32_t i = 0; i < 3; i++) {
				updates[i] += actions[i] == RT_SCHEDULER_REBUILD;
			}
		}
		CHECK(updates[0] > updates[1] * 2); // Near, so large on screen.
		CHECK(updates[1] >= 5);
		CHECK(updates[2] >= 5);
	}
	SUBCASE("one over the build budget and the budget's own builds don't hold each other") {
		Harness h;
		RTSchedulerBudgets budgets;
		budgets.build_triangles = 250;
		h.scheduler.set_budgets(budgets);
		h.context.pixels_per_metre = 1e6f;
		LocalVector<RTSchedulerItem> items = make_items_with(4, RSE::RT_BLAS_UPDATE_REBUILD);
		items[1].triangle_count = 1000;
		items[3].triangle_count = 1000;
		h.frame(items);
		uint32_t updates[2] = {};
		for (uint32_t f = 0; f < 6; f++) {
			const LocalVector<RTSchedulerAction> &actions = h.frame(items);
			CHECK(actions[0] == RT_SCHEDULER_REBUILD);
			CHECK(actions[2] == RT_SCHEDULER_REBUILD);
			CHECK(count_actions(actions, RT_SCHEDULER_REBUILD) == 3);
			updates[0] += actions[1] == RT_SCHEDULER_REBUILD;
			updates[1] += actions[3] == RT_SCHEDULER_REBUILD;
		}
		CHECK(updates[0] + updates[1] == 6);
		CHECK(updates[0] >= 2);
		CHECK(updates[1] >= 2);
	}
	SUBCASE("a huge one still updates within the staleness bound") {
		Harness h;
		RTSchedulerBudgets budgets;
		budgets.build_triangles = 100;
		h.scheduler.set_budgets(budgets);
		const LocalVector<RTSchedulerItem> items = make_items_with(1, RSE::RT_BLAS_UPDATE_REBUILD, 100000);
		h.frame(items);
		for (uint32_t f = 1; f < budgets.max_stale_frames; f++) {
			CHECK(h.frame(items)[0] == RT_SCHEDULER_HOLD);
		}
		CHECK(h.frame(items)[0] == RT_SCHEDULER_REBUILD);
	}
}

TEST_CASE("[RTDynamicScheduler] An instance's BLAS update mode overrides its shader's unless it is auto") {
	CHECK(rt_resolve_blas_update(RSE::RT_BLAS_UPDATE_AUTO, RSE::RT_BLAS_UPDATE_REFIT) == RSE::RT_BLAS_UPDATE_REFIT);
	CHECK(rt_resolve_blas_update(RSE::RT_BLAS_UPDATE_AUTO, RSE::RT_BLAS_UPDATE_AUTO) == RSE::RT_BLAS_UPDATE_AUTO);
	CHECK(rt_resolve_blas_update(RSE::RT_BLAS_UPDATE_REBUILD, RSE::RT_BLAS_UPDATE_REFIT) == RSE::RT_BLAS_UPDATE_REBUILD);
	CHECK(rt_resolve_blas_update(RSE::RT_BLAS_UPDATE_REFIT, RSE::RT_BLAS_UPDATE_REBUILD) == RSE::RT_BLAS_UPDATE_REFIT);
}

TEST_CASE("[RTDynamicScheduler] Structure changes force a build") {
	Harness h;
	LocalVector<RTSchedulerItem> items = make_items(1);
	h.frame(items);
	h.frame(items);
	items[0].needs_build = true;
	CHECK(h.frame(items)[0] == RT_SCHEDULER_REBUILD);
}

TEST_CASE("[RTDynamicScheduler] Budgets cap operations and triangles") {
	SUBCASE("max_operations") {
		Harness h;
		RTSchedulerBudgets budgets;
		budgets.max_operations = 3;
		h.scheduler.set_budgets(budgets);
		const LocalVector<RTSchedulerItem> items = make_items(10);
		const LocalVector<RTSchedulerAction> &actions = h.frame(items);
		CHECK(count_actions(actions, RT_SCHEDULER_HOLD) == 7);
		CHECK(h.scheduler.get_stats().get_updated() == 3);
		CHECK(h.scheduler.get_stats().budget_limited == 7);
	}
	SUBCASE("build triangles downgrade rebuild-due items to refits") {
		Harness h;
		RTSchedulerBudgets budgets;
		budgets.build_triangles = 250;
		budgets.rebuild_interval_frames = 1;
		h.scheduler.set_budgets(budgets);
		const LocalVector<RTSchedulerItem> items = make_items(4);
		// Mandatory builds spread over two frames under the 250-triangle budget.
		CHECK(count_actions(h.frame(items), RT_SCHEDULER_REBUILD) == 2);
		CHECK(count_actions(h.frame(items), RT_SCHEDULER_REBUILD) == 2);
		const LocalVector<RTSchedulerAction> &actions = h.frame(items);
		CHECK(count_actions(actions, RT_SCHEDULER_REBUILD) == 2);
		CHECK(count_actions(actions, RT_SCHEDULER_REFIT) == 2);
		CHECK(h.scheduler.get_stats().build_triangles <= 250);
	}
	SUBCASE("update triangles") {
		Harness h;
		RTSchedulerBudgets budgets;
		budgets.update_triangles = 300;
		h.scheduler.set_budgets(budgets);
		const LocalVector<RTSchedulerItem> items = make_items(5);
		h.frame(items);
		const LocalVector<RTSchedulerAction> &actions = h.frame(items);
		CHECK(count_actions(actions, RT_SCHEDULER_REFIT) == 3);
		CHECK(h.scheduler.get_stats().refit_triangles == 300);
		CHECK(h.scheduler.get_stats().budget_limited == 2);
	}
}

TEST_CASE("[RTDynamicScheduler] An oversized new item still builds when it comes first") {
	Harness h;
	RTSchedulerBudgets budgets;
	budgets.build_triangles = 500000;
	h.scheduler.set_budgets(budgets);
	LocalVector<RTSchedulerItem> items = make_items(3000, 10);
	RTSchedulerItem big = make_item(5000, 400000 * 2);
	h.estimator.visibility[5000] = 1.0f;
	items.push_back(big);
	const LocalVector<RTSchedulerAction> &actions = h.frame(items);
	CHECK(actions[items.size() - 1] == RT_SCHEDULER_REBUILD);
	CHECK(h.scheduler.get_stats().get_updated() <= budgets.max_operations);
}

TEST_CASE("[RTDynamicScheduler] An oversized item still refits when it comes first") {
	Harness h;
	RTSchedulerBudgets budgets;
	budgets.update_triangles = 1500000;
	budgets.build_triangles = 500000;
	h.scheduler.set_budgets(budgets);
	LocalVector<RTSchedulerItem> items;
	items.push_back(make_item(0, 2800000));
	items[0].blas_update = RSE::RT_BLAS_UPDATE_REFIT;
	h.frame(items); // its first build
	for (int i = 0; i < 3; i++) {
		const LocalVector<RTSchedulerAction> &actions = h.frame(items);
		CHECK(actions[0] == RT_SCHEDULER_REFIT);
	}
	// Beside small items it still comes first once it is stale, and the small ones keep the budget's rule.
	items.push_back(make_item(1, 100));
	h.frame(items);
	const LocalVector<RTSchedulerAction> &actions = h.frame(items);
	CHECK(count_actions(actions, RT_SCHEDULER_HOLD) <= 1);
}

TEST_CASE("[RTDynamicScheduler] A group updates or holds as one") {
	// A plant's records and its parts (mesh_set_parts): 26 surfaces whose triangles together exceed the refit
	// budget. Ungrouped, some would be held every frame and lag the rest.
	Harness h;
	RTSchedulerBudgets budgets;
	budgets.update_triangles = 1500000;
	budgets.build_triangles = 500000;
	h.scheduler.set_budgets(budgets);
	LocalVector<RTSchedulerItem> items;
	for (uint32_t i = 0; i < 26; i++) {
		items.push_back(make_item(i, 106000));
		items[i].blas_update = RSE::RT_BLAS_UPDATE_REFIT;
		items[i].group = 7;
	}
	// Built together on their first frame, past the build budget, as the frame's first build.
	CHECK(count_actions(h.frame(items), RT_SCHEDULER_REBUILD) == 26);
	for (int f = 0; f < 3; f++) {
		CHECK(count_actions(h.frame(items), RT_SCHEDULER_REFIT) == 26);
		CHECK(h.scheduler.get_stats().held == 0);
	}
	// A second group that would take the budget past its limit waits whole; the turn passes to it next frame.
	LocalVector<RTSchedulerItem> two;
	for (const RTSchedulerItem &item : items) {
		two.push_back(item);
	}
	for (uint32_t i = 0; i < 4; i++) {
		RTSchedulerItem item = make_item(26 + i, 300000);
		item.blas_update = RSE::RT_BLAS_UPDATE_REFIT;
		item.group = 9;
		two.push_back(item);
	}
	h.frame(two); // the new group builds
	for (int f = 0; f < 4; f++) {
		const LocalVector<RTSchedulerAction> &actions = h.frame(two);
		uint32_t first = 0;
		uint32_t second = 0;
		for (uint32_t i = 0; i < two.size(); i++) {
			(i < 26 ? first : second) += actions[i] == RT_SCHEDULER_REFIT ? 1 : 0;
		}
		CHECK((first == 0 || first == 26));
		CHECK((second == 0 || second == 4));
		CHECK(first + second > 0);
		CHECK(h.scheduler.get_stats().held == two.size() - first - second);
	}
}

// Dynamic BLAS compaction: auto items refit until their bounds grow (docs/ideas/dynamic-blas-compaction.md).
static RTSchedulerBudgets refit_by_bounds_budgets() {
	RTSchedulerBudgets budgets;
	budgets.rebuild_interval_frames = 4;
	budgets.refit_area_ratio = 1.5f;
	return budgets;
}

TEST_CASE("[RTDynamicScheduler] With a refit area ratio, auto items refit until their AABB grows") {
	Harness h;
	h.scheduler.set_budgets(refit_by_bounds_budgets());
	LocalVector<RTSchedulerItem> items = make_items(1);
	CHECK(h.frame(items)[0] == RT_SCHEDULER_REBUILD);
	for (int f = 0; f < 12; f++) {
		CHECK_MESSAGE(h.frame(items)[0] == RT_SCHEDULER_REFIT, "No periodic rebuild while the bounds hold.");
	}
	items[0].aabb.size = Vector3(2, 2, 2); // Area x4.
	CHECK(h.frame(items)[0] == RT_SCHEDULER_REBUILD);
	CHECK(h.scheduler.get_stats().measured_rebuilds == 0);
	CHECK(h.frame(items)[0] == RT_SCHEDULER_REFIT);
}

TEST_CASE("[RTDynamicScheduler] Measured bounds rebuild an item whose fixed AABB hides a collapsed first build") {
	Harness h;
	h.scheduler.set_budgets(refit_by_bounds_budgets());
	const LocalVector<RTSchedulerItem> items = make_items(1);
	REQUIRE(h.frame(items)[0] == RT_SCHEDULER_REBUILD);
	const RTSchedulerMeasureTag build_tag = h.scheduler.get_measure_tag(items[0], RT_SCHEDULER_REBUILD);
	REQUIRE(build_tag.slot == 0);
	CHECK(build_tag.rebuilt);
	REQUIRE(h.frame(items)[0] == RT_SCHEDULER_REFIT);
	const RTSchedulerMeasureTag refit_tag = h.scheduler.get_measure_tag(items[0], RT_SCHEDULER_REFIT);
	CHECK_FALSE(refit_tag.rebuilt);

	// The build ran on points all in one place (positions not written yet); the refit's points have their real extent.
	h.scheduler.apply_measured_area(build_tag, 0.0f);
	CHECK_MESSAGE(h.frame(items)[0] == RT_SCHEDULER_REFIT, "No growth is known until the refit's measurement is in.");
	h.scheduler.apply_measured_area(refit_tag, 0.5f);
	CHECK(h.frame(items)[0] == RT_SCHEDULER_REBUILD);
	CHECK(h.scheduler.get_stats().measured_rebuilds == 1);

	// Measurements of the old build arrive late and are dropped; the new build's are compared from scratch.
	h.scheduler.apply_measured_area(refit_tag, 4.0f);
	CHECK(h.frame(items)[0] == RT_SCHEDULER_REFIT);
}

TEST_CASE("[RTDynamicScheduler] Measured bounds within the ratio keep refitting") {
	Harness h;
	h.scheduler.set_budgets(refit_by_bounds_budgets());
	const LocalVector<RTSchedulerItem> items = make_items(1);
	h.frame(items);
	const RTSchedulerMeasureTag build_tag = h.scheduler.get_measure_tag(items[0], RT_SCHEDULER_REBUILD);
	h.frame(items);
	const RTSchedulerMeasureTag refit_tag = h.scheduler.get_measure_tag(items[0], RT_SCHEDULER_REFIT);
	h.scheduler.apply_measured_area(build_tag, 1.0f);
	h.scheduler.apply_measured_area(refit_tag, 1.4f);
	CHECK(h.frame(items)[0] == RT_SCHEDULER_REFIT);
	h.scheduler.apply_measured_area(refit_tag, 1.6f);
	CHECK(h.frame(items)[0] == RT_SCHEDULER_REBUILD);
}

TEST_CASE("[RTDynamicScheduler] A bounds rebuild of an oversized item is taken as the frame's first build") {
	Harness h;
	RTSchedulerBudgets budgets = refit_by_bounds_budgets();
	budgets.build_triangles = 500000;
	h.scheduler.set_budgets(budgets);
	LocalVector<RTSchedulerItem> items;
	items.push_back(make_item(0, 2800000));
	REQUIRE(h.frame(items)[0] == RT_SCHEDULER_REBUILD);
	CHECK(h.frame(items)[0] == RT_SCHEDULER_REFIT);
	items[0].aabb.size = Vector3(2, 2, 2);
	CHECK(h.frame(items)[0] == RT_SCHEDULER_REBUILD);
}

TEST_CASE("[RTDynamicScheduler] Only auto items under a refit area ratio are measured") {
	Harness h;
	LocalVector<RTSchedulerItem> items = make_items(2);
	items[1].blas_update = RSE::RT_BLAS_UPDATE_REFIT;
	h.frame(items);
	CHECK_MESSAGE(h.scheduler.get_measure_tag(items[0], RT_SCHEDULER_REBUILD).slot == UINT32_MAX, "Periodic rebuilds need no measurement.");
	h.scheduler.set_budgets(refit_by_bounds_budgets());
	h.frame(items);
	CHECK(h.scheduler.get_measure_tag(items[0], RT_SCHEDULER_REFIT).slot == 0);
	CHECK(h.scheduler.get_measure_tag(items[1], RT_SCHEDULER_REFIT).slot == UINT32_MAX);
	CHECK(h.scheduler.get_measure_tag(items[0], RT_SCHEDULER_HOLD).slot == UINT32_MAX);
}

TEST_CASE("[RTDynamicScheduler] New items build before structure changes of existing ones") {
	Harness h;
	RTSchedulerBudgets budgets;
	budgets.max_operations = 1;
	h.scheduler.set_budgets(budgets);
	LocalVector<RTSchedulerItem> items;
	items.push_back(make_item(0));
	h.frame(items);

	items[0].needs_build = true;
	h.estimator.visibility[0] = 1.0f;
	items.push_back(make_item(1));
	h.estimator.visibility[1] = 0.0f;
	const LocalVector<RTSchedulerAction> &actions = h.frame(items);
	CHECK(actions[1] == RT_SCHEDULER_REBUILD);
	CHECK(actions[0] == RT_SCHEDULER_HOLD);
}

TEST_CASE("[RTDynamicScheduler] Higher visibility is updated first") {
	Harness h;
	RTSchedulerBudgets budgets;
	budgets.max_operations = 1;
	h.scheduler.set_budgets(budgets);
	LocalVector<RTSchedulerItem> items = make_items(3);
	h.estimator.visibility[0] = 0.1f;
	h.estimator.visibility[1] = 0.9f;
	h.estimator.visibility[2] = 0.5f;
	CHECK(h.frame(items)[1] == RT_SCHEDULER_REBUILD);
	CHECK(h.frame(items)[2] == RT_SCHEDULER_REBUILD);
	CHECK(h.frame(items)[0] == RT_SCHEDULER_REBUILD);
}

TEST_CASE("[RTDynamicScheduler] Equal scores take turns") {
	Harness h;
	RTSchedulerBudgets budgets;
	budgets.max_operations = 2;
	budgets.max_stale_frames = 1000;
	h.scheduler.set_budgets(budgets);
	const LocalVector<RTSchedulerItem> items = make_items(8);
	for (int i = 0; i < 4; i++) {
		h.frame(items); // Initial builds, two per frame.
	}
	HashMap<uint32_t, int> updates;
	for (int f = 0; f < 8; f++) {
		const LocalVector<RTSchedulerAction> &actions = h.frame(items);
		for (uint32_t i = 0; i < actions.size(); i++) {
			if (actions[i] != RT_SCHEDULER_HOLD) {
				updates[i]++;
			}
		}
	}
	for (uint32_t i = 0; i < items.size(); i++) {
		CHECK_MESSAGE(updates[i] == 2, vformat("Item %d was updated %d times in 8 frames.", i, updates[i]));
	}
}

TEST_CASE("[RTDynamicScheduler] Estimator holds and safety nets") {
	Harness h;
	RTSchedulerBudgets budgets;
	budgets.max_stale_frames = 5;
	h.scheduler.set_budgets(budgets);
	LocalVector<RTSchedulerItem> items = make_items(1);
	h.estimator.held.insert(0);

	CHECK_MESSAGE(h.frame(items)[0] == RT_SCHEDULER_REBUILD, "Mandatory builds ignore holds.");
	for (int i = 0; i < 4; i++) {
		CHECK(h.frame(items)[0] == RT_SCHEDULER_HOLD);
		CHECK(h.scheduler.get_stats().invisible == 1);
	}
	CHECK_MESSAGE(h.frame(items)[0] != RT_SCHEDULER_HOLD, "max_stale_frames forces an update.");

	CHECK(h.frame(items)[0] == RT_SCHEDULER_HOLD);
	items[0].aabb.position += Vector3(5, 0, 0);
	CHECK_MESSAGE(h.frame(items)[0] != RT_SCHEDULER_HOLD, "Moving more than its radius forces an update.");
}

TEST_CASE("[RTDynamicScheduler] A reused slot with a new generation starts over") {
	Harness h;
	LocalVector<RTSchedulerItem> items = make_items(1);
	h.frame(items);
	CHECK(h.frame(items)[0] == RT_SCHEDULER_REFIT);
	items[0].gen = 2;
	CHECK(h.scheduler.get_frames_since_update(0, 2) == UINT32_MAX);
	CHECK(h.frame(items)[0] == RT_SCHEDULER_REBUILD);
	CHECK(h.scheduler.get_frames_since_update(0, 1) == UINT32_MAX);
	CHECK(h.scheduler.get_frames_since_update(0, 2) == 0);
}

TEST_CASE("[RTDynamicScheduler] Viewports share the frame's budgets and shared entries") {
	Harness h;
	RTSchedulerBudgets budgets;
	budgets.max_operations = 5;
	h.scheduler.set_budgets(budgets);
	const LocalVector<RTSchedulerItem> shared = make_items(3);
	h.frame(shared);
	h.context.frame++;
	h.scheduler.begin_frame(h.context.frame);
	CHECK(count_actions(h.run(shared, 0), RT_SCHEDULER_REFIT) == 3);
	CHECK_MESSAGE(count_actions(h.run(shared, 1), RT_SCHEDULER_HOLD) == 3, "Entries updated by viewport 0 this frame are not redone.");

	LocalVector<RTSchedulerItem> own;
	for (uint32_t i = 0; i < 4; i++) {
		own.push_back(make_item(100 + i));
	}
	CHECK(count_actions(h.run(own, 1), RT_SCHEDULER_REBUILD) == 2);
	CHECK(h.scheduler.get_stats().get_updated() == 5);
}

TEST_CASE("[RTDynamicScheduler] CPU estimator ranks by apparent size") {
	RTCpuVisibilityEstimator estimator;
	RTSchedulerFrameContext context;
	estimator.begin_frame(context);

	RTSchedulerItem near_item = make_item(0);
	near_item.aabb = AABB(Vector3(-0.5, -0.5, -5.5), Vector3(1, 1, 1));
	RTSchedulerItem far_item = near_item;
	far_item.aabb.position.z = -50.5;
	CHECK(estimator.get_visibility(near_item) > estimator.get_visibility(far_item));

	RTSchedulerItem behind = near_item;
	behind.aabb.position.z = 4.5;
	behind.in_frustum = false;
	CHECK(estimator.get_visibility(behind) > 0.0f);
	CHECK(estimator.get_visibility(behind) == doctest::Approx(estimator.get_visibility(near_item) * estimator.get_offscreen_weight()));

	RTSchedulerItem inside = near_item;
	inside.aabb = AABB(Vector3(-2, -2, -2), Vector3(4, 4, 4));
	CHECK_MESSAGE(estimator.get_visibility(inside) == doctest::Approx(1.0f), "A camera inside the bounds sees it fully.");
	CHECK(estimator.should_hold(near_item) == false);
}

TEST_CASE("[RenderRaytracing][Scheduler] A trace cost measured before a scene swap or a camera cut is stale") {
	RTTraceContent last;
	RTTraceContent now;
	now.valid = true;
	now.primitives = 6000000;
	now.instances = 4000;
	CHECK_MESSAGE(rt_trace_content_changed(last, now), "A view's first trace has no cost yet.");
	last = now;
	CHECK_FALSE(rt_trace_content_changed(last, now));

	now.primitives = 6900000;
	now.instances = 3500;
	now.camera.origin = Vector3(1, 0, 1);
	now.camera.basis = Basis(Vector3(0, 1, 0), Math::deg_to_rad(20.0));
	CHECK_FALSE_MESSAGE(rt_trace_content_changed(last, now), "A moving view of a streaming scene keeps its cost.");

	now = last;
	now.primitives = 8000000;
	CHECK(rt_trace_content_changed(last, now));
	now = last;
	now.primitives = 3000000;
	CHECK_MESSAGE(rt_trace_content_changed(last, now), "A smaller scene can cost more a sample.");
	now = last;
	now.instances = 2000;
	CHECK(rt_trace_content_changed(last, now));
	now = last;
	now.camera.origin = Vector3(0, 20, 0);
	CHECK(rt_trace_content_changed(last, now));
	now = last;
	now.camera.basis = Basis(Vector3(0, 1, 0), Math::deg_to_rad(90.0));
	CHECK(rt_trace_content_changed(last, now));
}

} // namespace TestRenderRaytracingScheduler

#endif // RD_ENABLED
